// Command sv1-fan-curve drives the CF-SV1 fan from CPU/skin temperatures.
// It replaces the old shell poller: no per-poll subprocesses, no forks for
// sysfs reads, and a persistent D-Bus connection for the power profile.
package main

import (
	"bufio"
	"encoding/json"
	"log"
	"net"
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

const confPath = "/etc/sv1-fan-curve.conf"

type point struct{ temp, speed int }

type config struct {
	poll, hyst, maxSpeed int
	quietBelow, quietSpeed int
	profileInterval int
	socket string
	minSpeed map[string]int
	points map[string][]point
}

func defaults() config {
	return config{
		poll: 5, hyst: 3, maxSpeed: 100,
		quietBelow: 50, quietSpeed: 10,
		profileInterval: 3,
		socket: "/run/panafanpwr/panafanpwr.sock",
		minSpeed: map[string]int{"balanced": 10, "performance": 20},
		points: map[string][]point{},
	}
}

func loadConfig() config {
	c := defaults()
	f, err := os.Open(confPath)
	if err != nil {
		log.Printf("cannot read %s: %v; using defaults", confPath, err)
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
		k, v = strings.TrimSpace(k), strings.TrimSpace(v)
		v = strings.Trim(v, `"'`)
		switch k {
		case "POLL":
			c.poll = atoi(v, c.poll)
		case "HYST":
			c.hyst = atoi(v, c.hyst)
		case "MAX_SPEED":
			c.maxSpeed = atoi(v, c.maxSpeed)
		case "QUIET_BELOW":
			c.quietBelow = atoi(v, c.quietBelow)
		case "QUIET_SPEED":
			c.quietSpeed = atoi(v, c.quietSpeed)
		case "PROFILE_INTERVAL":
			c.profileInterval = atoi(v, c.profileInterval)
		case "PANAFANPWR_SOCKET":
			c.socket = v
		case "MIN_BALANCED":
			c.minSpeed["balanced"] = atoi(v, c.minSpeed["balanced"])
		case "MIN_PERFORMANCE":
			c.minSpeed["performance"] = atoi(v, c.minSpeed["performance"])
		case "POINTS_BALANCED":
			c.points["balanced"] = parsePoints(v)
		case "POINTS_PERFORMANCE":
			c.points["performance"] = parsePoints(v)
		}
	}
	if c.poll < 1 {
		c.poll = 1
	}
	if c.profileInterval < 1 {
		c.profileInterval = 1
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

func parsePoints(s string) []point {
	var out []point
	for _, f := range strings.Fields(s) {
		th, sp, ok := strings.Cut(f, ":")
		if !ok {
			continue
		}
		t, s1 := atoi(th, -1), atoi(sp, -1)
		if t >= 0 && s1 >= 0 {
			out = append(out, point{t, s1})
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].temp < out[j].temp })
	return out
}

func readTemp(path string) int {
	b, err := os.ReadFile(path)
	if err != nil {
		return 0
	}
	n, err := strconv.Atoi(strings.TrimSpace(string(b)))
	if err != nil || n < 0 {
		return 0
	}
	return n / 1000
}

func glob(pattern string) []string {
	m, _ := filepath.Glob(pattern)
	return m
}

func cpuTemp() int {
	files := glob("/sys/devices/platform/coretemp.0/hwmon/hwmon*/temp*_input")
	files = append(files, glob("/sys/devices/system/cpu/coretemp.0/hwmon/hwmon*/temp*_input")...)
	max := 0
	for _, f := range files {
		if t := readTemp(f); t > max {
			max = t
		}
	}
	return max
}

var skinZones = map[string]bool{
	"acpitz": true, "SEN1": true, "SEN2": true,
	"SEN3": true, "SEN4": true, "SEN6": true,
}

func skinTemp() int {
	max := 0
	for _, z := range glob("/sys/class/thermal/thermal_zone*") {
		b, err := os.ReadFile(filepath.Join(z, "type"))
		if err != nil || !skinZones[strings.TrimSpace(string(b))] {
			continue
		}
		if t := readTemp(filepath.Join(z, "temp")); t > max {
			max = t
		}
	}
	return max
}

func activeProfile(conn *dbus.Conn) string {
	if conn == nil {
		return "balanced"
	}
	var v dbus.Variant
	err := conn.BusObject().Call(
		"org.freedesktop.DBus.Properties.Get", 0,
		"org.freedesktop.UPower.PowerProfiles", "ActiveProfile").Store(&v)
	if err != nil {
		return "balanced"
	}
	s, _ := v.Value().(string)
	return s
}

func setFanSpeed(socket string, speed int) error {
	conn, err := net.DialTimeout("unix", socket, 2*time.Second)
	if err != nil {
		return err
	}
	defer conn.Close()
	msg := map[string]interface{}{"command": "fan-speed", "value": speed}
	if err := json.NewEncoder(conn).Encode(msg); err != nil {
		return err
	}
	var resp map[string]interface{}
	_ = json.NewDecoder(conn).Decode(&resp)
	return nil
}

func speedFor(c config, profile string, t int) int {
	pts := c.points[profile]
	if len(pts) == 0 {
		pts = c.points["balanced"]
	}
	speed := c.minSpeed[profile]
	if speed == 0 {
		speed = c.minSpeed["balanced"]
	}
	for _, p := range pts {
		if t >= p.temp {
			speed = p.speed
		}
	}
	return speed
}

func main() {
	c := loadConfig()
	log.SetFlags(log.LstdFlags)
	log.Printf("sv1-fan-curve: poll=%ds quiet=%dC/%d%% socket=%s",
		c.poll, c.quietBelow, c.quietSpeed, c.socket)

	conn, err := dbus.SystemBus()
	if err != nil {
		log.Printf("D-Bus unavailable (%v); assuming balanced", err)
		conn = nil
	}
	if conn != nil {
		defer conn.Close()
	}

	sig := make(chan os.Signal, 1)
	signal.Notify(sig, syscall.SIGINT, syscall.SIGTERM)

	tick := 0
	profile := ""
	lastSpeed, lastT := -1, -999
	lastQuiet := false
	timer := time.NewTicker(time.Duration(c.poll) * time.Second)
	defer timer.Stop()

	for {
		select {
		case <-sig:
			return
		case <-timer.C:
		}
		tick++
		if profile == "" || tick%c.profileInterval == 0 {
			profile = activeProfile(conn)
		}

		cpu, skin := cpuTemp(), skinTemp()
		t := cpu
		if skin > t {
			t = skin
		}

		var speed int
		quiet := t < c.quietBelow
		switch profile {
		case "power-saver":
			if lastSpeed != -1 {
				_ = setFanSpeed(c.socket, 0)
				lastSpeed = -1
			}
			continue
		case "performance":
			if quiet {
				speed = c.quietSpeed
			} else {
				speed = speedFor(c, "performance", t)
			}
		default:
			if quiet {
				speed = c.quietSpeed
			} else {
				speed = speedFor(c, "balanced", t)
			}
		}
		if cpu >= 95 {
			speed = 100
		}
		if speed > c.maxSpeed {
			speed = c.maxSpeed
		}

		changed := speed != lastSpeed &&
			(lastSpeed < 0 || quiet != lastQuiet ||
				t >= lastT+c.hyst || t <= lastT-c.hyst)
		if changed {
			if err := setFanSpeed(c.socket, speed); err == nil {
				lastSpeed, lastT, lastQuiet = speed, t, quiet
			} else {
				log.Printf("fan-speed %d: %v", speed, err)
			}
		}
	}
}
