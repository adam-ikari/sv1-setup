// Command sv1-autobrightness adjusts the panel backlight to the ambient light
// reported by the ACPI ALS (acpi-als). Plasma 6.8 has no built-in automatic
// brightness, so this daemon fills the gap:
//
//   - lux -> percent curve, interpolated in log space, smoothed over time
//   - step limiting and hysteresis so the panel never flickers
//   - manual changes (brightness slider, powerdevil dimming) pause the daemon
//   - idle sessions and a disabled KCM switch stop all writes
//
// Everything is read from sysfs and D-Bus directly: no external commands.
package main

import (
	"bufio"
	"flag"
	"log"
	"math"
	"os"
	"os/signal"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"syscall"
	"time"

	"github.com/godbus/dbus/v5"
)

const confPath = "/etc/sv1-autobrightness.conf"

type point struct {
	lux float64 // log10(lux+1)
	pct int
}

type config struct {
	poll          int // ambient sensor sample interval, seconds
	updateMS      int // backlight interpolation interval, milliseconds
	transitionMS  int // smooth transition duration, milliseconds
	manualTimeout int
	minPct        int
	maxPct        int
	hyst          float64
	alpha         float64 // lux EMA weight per sensor sample
	enabled       bool
	flagPath      string
	backlightDir  string
	sensorName    string
	curve         []point
}

func defaults() config {
	return config{
		poll:          2,
		updateMS:      50,
		transitionMS:  1500,
		manualTimeout: 60,
		minPct:        12,
		maxPct:        100,
		hyst:          1.0,
		alpha:         0.35,
		enabled:       true,
		flagPath:      "/tmp/sv1-autobrightness-flag",
		backlightDir:  "/sys/class/backlight/intel_backlight",
		sensorName:    "acpi-als",
		curve:         parseCurve("0:12 5:16 15:22 40:30 100:40 250:52 600:68 1200:85 2500:100"),
	}
}

func loadConfig(path string) config {
	c := defaults()
	f, err := os.Open(path)
	if err != nil {
		return c
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" || strings.HasPrefix(line, "#") {
			continue
		}
		k, v, ok := strings.Cut(line, "=")
		if !ok {
			continue
		}
		k, v = strings.TrimSpace(k), strings.Trim(strings.TrimSpace(v), `"'`)
		switch k {
		case "ENABLED":
			c.enabled = v != "0" && !strings.EqualFold(v, "false")
		case "POLL":
			c.poll = atoi(v, c.poll)
		case "UPDATE_MS":
			c.updateMS = atoi(v, c.updateMS)
		case "TRANSITION_MS":
			c.transitionMS = atoi(v, c.transitionMS)
		case "MANUAL_TIMEOUT":
			c.manualTimeout = atoi(v, c.manualTimeout)
		case "MIN_PERCENT":
			c.minPct = atoi(v, c.minPct)
		case "MAX_PERCENT":
			c.maxPct = atoi(v, c.maxPct)
		case "HYST":
			if n, err := strconv.ParseFloat(v, 64); err == nil {
				c.hyst = n
			}
		case "STEP", "RATE":
			// Legacy settings are intentionally ignored: smoothness is now
			// controlled by UPDATE_MS and TRANSITION_MS instead.
		case "ALPHA":
			if a, err := strconv.ParseFloat(v, 64); err == nil {
				c.alpha = a
			}
		case "FLAG":
			c.flagPath = v
		case "BACKLIGHT":
			c.backlightDir = v
		case "SENSOR":
			c.sensorName = v
		case "CURVE":
			c.curve = parseCurve(v)
		}
	}
	if c.poll < 1 {
		c.poll = 1
	}
	if c.updateMS < 20 {
		c.updateMS = 20
	}
	if c.transitionMS < 200 {
		c.transitionMS = 200
	}
	if c.minPct < 1 {
		c.minPct = 1
	}
	if c.maxPct > 100 {
		c.maxPct = 100
	}
	if c.maxPct < c.minPct {
		c.maxPct = c.minPct
	}
	if c.hyst < 0 {
		c.hyst = 0
	}
	if c.alpha <= 0 || c.alpha > 1 {
		c.alpha = 0.35
	}
	if len(c.curve) == 0 {
		c.curve = defaults().curve
	}
	return c
}

func atoi(s string, fallback int) int {
	n, err := strconv.Atoi(strings.TrimSpace(s))
	if err != nil {
		return fallback
	}
	return n
}

func parseCurve(s string) []point {
	var out []point
	for _, f := range strings.Fields(s) {
		luxS, pctS, ok := strings.Cut(f, ":")
		if !ok {
			continue
		}
		lux, err1 := strconv.ParseFloat(luxS, 64)
		pct, err2 := strconv.Atoi(pctS)
		if err1 != nil || err2 != nil || lux < 0 {
			continue
		}
		out = append(out, point{math.Log10(lux + 1), pct})
	}
	sort.Slice(out, func(i, j int) bool { return out[i].lux < out[j].lux })
	return out
}

func readInt(path string) (int, error) {
	b, err := os.ReadFile(path)
	if err != nil {
		return 0, err
	}
	return strconv.Atoi(strings.TrimSpace(string(b)))
}

func findSensor(name string) string {
	dirs, _ := filepath.Glob("/sys/bus/iio/devices/iio:device*")
	for _, d := range dirs {
		b, err := os.ReadFile(filepath.Join(d, "name"))
		if err != nil {
			continue
		}
		if strings.TrimSpace(string(b)) == name {
			return d
		}
	}
	return ""
}

func findBacklight(preferred string) string {
	if _, err := os.Stat(filepath.Join(preferred, "brightness")); err == nil {
		return preferred
	}
	dirs, _ := filepath.Glob("/sys/class/backlight/*")
	for _, d := range dirs {
		if _, err := os.Stat(filepath.Join(d, "brightness")); err == nil {
			return d
		}
	}
	return ""
}

// flagState is the user-facing switch and limits written by the KCM bridge.
type flagState struct {
	present    bool
	enabled    bool
	minPct     int
	maxPct     int
	haveLimits bool
}

func readFlag(path string) (flagState, time.Time) {
	st := flagState{}
	f, err := os.Open(path)
	if err != nil {
		return st, time.Time{}
	}
	defer f.Close()
	fi, err := f.Stat()
	if err != nil {
		return st, time.Time{}
	}
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		k, v, ok := strings.Cut(line, "=")
		if !ok {
			continue
		}
		k, v = strings.TrimSpace(k), strings.TrimSpace(v)
		switch k {
		case "enabled":
			st.present = true
			st.enabled = v == "true"
		case "min":
			if n, err := strconv.Atoi(v); err == nil {
				st.present = true
				st.minPct = n
				st.haveLimits = true
			}
		case "max":
			if n, err := strconv.Atoi(v); err == nil {
				st.present = true
				st.maxPct = n
				st.haveLimits = true
			}
		}
	}
	return st, fi.ModTime()
}

// idleSession caches the logind session object path of seat0 so the daemon
// does not list all sessions on every poll.
type idleSession struct {
	conn *dbus.Conn
	path dbus.ObjectPath
	next time.Time
}

func (s *idleSession) refresh() {
	s.path = ""
	var sessions []struct {
		ID   string
		UID  uint32
		User string
		Seat string
		Path dbus.ObjectPath
	}
	if err := s.conn.Object("org.freedesktop.login1", "/org/freedesktop/login1").
		Call("org.freedesktop.login1.Manager.ListSessions", 0).Store(&sessions); err != nil {
		return
	}
	for _, sess := range sessions {
		if sess.Seat != "seat0" {
			continue
		}
		var active bool
		if err := s.conn.Object("org.freedesktop.login1", sess.Path).
			Call("org.freedesktop.DBus.Properties.Get", 0,
				"org.freedesktop.login1.Session", "Active").Store(&active); err != nil || !active {
			continue
		}
		s.path = sess.Path
		return
	}
}

// idle reports whether the active seat0 session is idle (screen dimmed/blanked
// by powerdevil), in which case the daemon must not fight the dimmer.
func (s *idleSession) idle() bool {
	if s.conn == nil {
		return false
	}
	now := time.Now()
	if s.path == "" || now.After(s.next) {
		s.refresh()
		s.next = now.Add(30 * time.Second)
	}
	if s.path == "" {
		return false
	}
	var idleHint bool
	if err := s.conn.Object("org.freedesktop.login1", s.path).
		Call("org.freedesktop.DBus.Properties.Get", 0,
			"org.freedesktop.login1.Session", "IdleHint").Store(&idleHint); err != nil {
		s.path = ""
		return false
	}
	return idleHint
}

func curvePct(c config, lux float64) int {
	l := math.Log10(lux + 1)
	if l <= c.curve[0].lux {
		return c.curve[0].pct
	}
	for i := 1; i < len(c.curve); i++ {
		a, b := c.curve[i-1], c.curve[i]
		if l <= b.lux {
			f := (l - a.lux) / (b.lux - a.lux)
			return int(math.Round(float64(a.pct) + f*float64(b.pct-a.pct)))
		}
	}
	return c.curve[len(c.curve)-1].pct
}

func main() {
	confFlag := flag.String("config", confPath, "configuration file")
	flag.Parse()
	c := loadConfig(*confFlag)
	log.SetFlags(log.LstdFlags)
	log.Printf("sv1-autobrightness: sample=%ds update=%dms transition=%dms min=%d%% max=%d%%",
		c.poll, c.updateMS, c.transitionMS, c.minPct, c.maxPct)

	var bus *dbus.Conn
	if conn, err := dbus.SystemBus(); err == nil {
		bus = conn
		defer bus.Close()
	} else {
		log.Printf("D-Bus unavailable (%v); idle detection disabled", err)
	}

	sensor := ""
	backlight := findBacklight(c.backlightDir)
	if backlight == "" {
		log.Printf("no backlight device found; retrying every %ds", c.poll)
	}

	var flag flagState
	var flagMod time.Time
	readFlagCached := func() flagState {
		fi, err := os.Stat(c.flagPath)
		if err != nil {
			flag, flagMod = flagState{}, time.Time{}
			return flag
		}
		if fi.ModTime() != flagMod {
			flag, flagMod = readFlag(c.flagPath)
		}
		return flag
	}

	probe := &idleSession{conn: bus}
	sig := make(chan os.Signal, 1)
	signal.Notify(sig, syscall.SIGINT, syscall.SIGTERM)

	// Sampling and rendering are deliberately separate: the light sensor is
	// cheap but noisy and needs only one read every few seconds, while the
	// backlight needs high-frequency interpolation to look smooth.
	sensorTimer := time.NewTicker(time.Duration(c.poll) * time.Second)
	renderTimer := time.NewTicker(time.Duration(c.updateMS) * time.Millisecond)
	defer sensorTimer.Stop()
	defer renderTimer.Stop()

	maxBright := 0
	lastRaw := -1 // last value written by us
	lastPct := -1.0
	smooth := math.NaN()
	pausedUntil := time.Time{}
	isIdle := false
	enabled := c.enabled
	minPct, maxPct := c.minPct, c.maxPct

	target := -1
	transFrom := 0.0
	transTo := 0
	transStart := time.Time{}

	initDevices := func() bool {
		if sensor == "" {
			sensor = findSensor(c.sensorName)
			if sensor == "" {
				return false
			}
			log.Printf("ambient light sensor: %s", sensor)
		}
		if backlight == "" {
			backlight = findBacklight(c.backlightDir)
			if backlight == "" {
				return false
			}
			log.Printf("backlight: %s", backlight)
		}
		if maxBright == 0 {
			n, err := readInt(filepath.Join(backlight, "max_brightness"))
			if err != nil || n <= 0 {
				return false
			}
			maxBright = n
			log.Printf("max_brightness: %d", maxBright)
		}
		return true
	}

	checkManual := func(actual int, now time.Time) bool {
		if lastRaw >= 0 && abs(actual-lastRaw) > maxBright/100 {
			log.Printf("brightness changed externally (%d -> %d); pausing %ds", lastRaw, actual, c.manualTimeout)
			pausedUntil = now.Add(time.Duration(c.manualTimeout) * time.Second)
			lastRaw = actual
			lastPct = float64(actual) * 100 / float64(maxBright)
			target = -1
			return true
		}
		return now.Before(pausedUntil)
	}

	startTransition := func(nextTarget, actual int, now time.Time) {
		if nextTarget == target {
			return
		}
		if lastPct < 0 {
			lastPct = float64(actual) * 100 / float64(maxBright)
			if lastPct < 1 {
				lastPct = 1
			}
		}
		if math.Abs(float64(nextTarget)-lastPct) < c.hyst {
			target = nextTarget
			return
		}
		transFrom = lastPct
		transTo = nextTarget
		transStart = now
		target = nextTarget
	}

	for {
		sensorSample := false
		select {
		case <-sig:
			return
		case <-sensorTimer.C:
			sensorSample = true
		case <-renderTimer.C:
		}

		now := time.Now()
		if !initDevices() {
			continue
		}
		actual, err := readInt(filepath.Join(backlight, "brightness"))
		if err != nil || checkManual(actual, now) {
			continue
		}

		if sensorSample {
			st := readFlagCached()
			enabled = c.enabled
			minPct, maxPct = c.minPct, c.maxPct
			if st.present {
				enabled = st.enabled
				if st.haveLimits {
					if st.minPct >= 1 && st.minPct <= 100 {
						minPct = st.minPct
					}
					if st.maxPct >= 1 && st.maxPct <= 100 {
						maxPct = st.maxPct
					}
					if maxPct < minPct {
						maxPct = minPct
					}
				}
			}

			isIdle = probe.idle()
			if isIdle || !enabled {
				// Never fight the dimmer, the screen blanker, or a user who
				// explicitly disabled automatic brightness.
				lastRaw, lastPct, target = actual, -1, -1
				continue
			}

			lux, err := readInt(filepath.Join(sensor, "in_illuminance_raw"))
			if err != nil {
				continue
			}
			l := math.Log10(float64(lux) + 1)
			if math.IsNaN(smooth) {
				smooth = l
			} else {
				smooth = c.alpha*l + (1-c.alpha)*smooth
			}

			nextTarget := curvePct(c, math.Pow(10, smooth)-1)
			if nextTarget < minPct {
				nextTarget = minPct
			}
			if nextTarget > maxPct {
				nextTarget = maxPct
			}
			startTransition(nextTarget, actual, now)
		}

		if !enabled || isIdle || target < 0 {
			continue
		}

		// Smoothstep gives zero velocity at both ends, so the transition has
		// no visible start/stop jerk. Rendering is independent of sampling.
		t := float64(now.Sub(transStart)) / float64(time.Duration(c.transitionMS)*time.Millisecond)
		if t < 0 {
			t = 0
		}
		if t > 1 {
			t = 1
		}
		eased := t * t * (3 - 2*t)
		pct := transFrom + (float64(transTo)-transFrom)*eased
		raw := int(math.Round(float64(maxBright) * pct / 100))
		if raw < 1 {
			raw = 1
		}
		if raw == lastRaw {
			continue
		}
		if err := os.WriteFile(filepath.Join(backlight, "brightness"), []byte(strconv.Itoa(raw)), 0644); err != nil {
			log.Printf("write brightness %d: %v", raw, err)
			continue
		}
		lastRaw, lastPct = raw, pct
	}
}

func abs(n int) int {
	if n < 0 {
		return -n
	}
	return n
}
