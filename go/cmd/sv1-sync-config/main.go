// Command sv1-sync-config translates the KDE KCM settings into the TOML used
// by wheelpad-go and feeds the internal-keyboard toggle to the root service.
// It replaces the old shell script: one pass over each file, no utility forks,
// and no daemon restart or file rewrite when nothing changed.
package main

import (
	"bufio"
	"fmt"
	"math"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
)

func main() {
	home, err := os.UserHomeDir()
	if err != nil {
		return
	}
	syncTouchpad(home)
	syncBrightness(home)
}

func syncTouchpad(home string) {
	rc := filepath.Join(home, ".config", "sv1touchpadrc")
	toml := filepath.Join(home, ".config", "wheelpad", "config.toml")
	const flag = "/tmp/sv1-jp106-flag"

	vals, err := readINI(rc)
	if err != nil {
		return
	}
	s := atoiDefault(vals["Sensitivity"], 55)
	if s < 0 {
		s = 0
	}
	if s > 100 {
		s = 100
	}
	v := atoiDefault(vals["DragSpeed"], 50)
	if v < 0 {
		v = 0
	}
	d := vals["TwoFingerDrag"]
	if d != "true" && d != "false" {
		d = "true"
	}
	j := vals["Jp106Keyboard"]
	if j != "true" && j != "false" {
		j = "false"
	}

	rad := fmt.Sprintf("%.3f", (30-0.26*float64(s))*math.Pi/180)
	speedValue := float64(v) / 50
	if speedValue < 0.2 {
		speedValue = 0.2
	}
	speed := fmt.Sprintf("%.2f", speedValue)

	changed, err := updateTOML(toml, rad, d, speed)
	if err != nil {
		fmt.Fprintln(os.Stderr, "sv1-sync-config:", err)
		return
	}
	if changed {
		cmd := exec.Command("systemctl", "--user", "restart", "wheelpad.service")
		_ = cmd.Run()
	}

	old := ""
	if b, err := os.ReadFile(flag); err == nil {
		old = strings.TrimSpace(string(b))
	}
	if old != j {
		_ = os.WriteFile(flag, []byte(j+"\n"), 0644)
	}
}

// syncBrightness feeds the auto-brightness KCM settings to the root daemon.
// The flag is only rewritten when the values actually change: the daemon
// re-reads it on mtime change, and needless writes would wake it up.
func syncBrightness(home string) {
	rc := filepath.Join(home, ".config", "sv1brightnessrc")
	const flag = "/tmp/sv1-autobrightness-flag"

	vals, err := readINI(rc)
	if err != nil {
		return
	}
	enabled := vals["Enabled"]
	if enabled != "true" && enabled != "false" {
		enabled = "true"
	}
	minPct := atoiDefault(vals["MinPercent"], 12)
	maxPct := atoiDefault(vals["MaxPercent"], 100)
	if minPct < 1 {
		minPct = 1
	}
	if minPct > 100 {
		minPct = 100
	}
	if maxPct < minPct {
		maxPct = minPct
	}
	if maxPct > 100 {
		maxPct = 100
	}

	want := fmt.Sprintf("enabled=%s\nmin=%d\nmax=%d\n", enabled, minPct, maxPct)
	if b, err := os.ReadFile(flag); err == nil && string(b) == want {
		return
	}
	_ = os.WriteFile(flag, []byte(want), 0644)
}

func readINI(path string) (map[string]string, error) {
	out := map[string]string{}
	f, err := os.Open(path)
	if err != nil {
		return out, err
	}
	defer f.Close()
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		line := strings.TrimSpace(sc.Text())
		if line == "" || strings.HasPrefix(line, "#") || strings.HasPrefix(line, "[") {
			continue
		}
		k, v, ok := strings.Cut(line, "=")
		if ok {
			out[strings.TrimSpace(k)] = strings.TrimSpace(v)
		}
	}
	return out, sc.Err()
}

func atoiDefault(s string, fallback int) int {
	n, err := strconv.Atoi(strings.TrimSpace(s))
	if err != nil {
		return fallback
	}
	return n
}

func updateTOML(path, rad, drag, speed string) (bool, error) {
	old := ""
	if b, err := os.ReadFile(path); err == nil {
		old = string(b)
	} else if !os.IsNotExist(err) {
		return false, err
	}

	lines := []string{}
	if old != "" {
		lines = strings.Split(strings.TrimRight(old, "\n"), "\n")
	} else {
		if err := os.MkdirAll(filepath.Dir(path), 0755); err != nil {
			return false, err
		}
		lines = strings.Split(strings.TrimRight(defaultTOML, "\n"), "\n")
	}

	hasGesture, hasDrag := false, false
	for i, line := range lines {
		switch {
		case strings.HasPrefix(strings.TrimSpace(line), "[gesture]"):
			hasGesture = true
		case strings.HasPrefix(line, "drag_speed"):
			hasDrag = true
		}
		key := strings.TrimSpace(strings.SplitN(line, "=", 2)[0])
		switch key {
		case "sensitivity":
			lines[i] = "sensitivity = " + rad
		case "two_finger_drag":
			lines[i] = "two_finger_drag = " + drag
		case "drag_speed":
			lines[i] = "drag_speed = " + speed
		}
	}

	if !hasGesture {
		lines = append(lines, "", "[gesture]",
			"two_finger_drag = "+drag, "drag_speed = "+speed)
	} else if !hasDrag {
		for i, line := range lines {
			if strings.HasPrefix(line, "two_finger_drag") {
				lines = append(lines[:i+1], append([]string{"drag_speed = " + speed}, lines[i+1:]...)...)
				break
			}
		}
	}

	newContent := strings.Join(lines, "\n") + "\n"
	if newContent == old {
		return false, nil
	}
	if err := os.WriteFile(path, []byte(newContent), 0644); err != nil {
		return false, err
	}
	return true, nil
}

const defaultTOML = `[device]
name = "Synaptics TM3562-003"

[wheelpad]
center_x = 264
center_y = 264
deadzone = 195
sensitivity = PLACEHOLDER
hires_step = 60
natural_scroll = false

[speed]
thresholds = [
  { velocity = 8.0, multiplier = 4 },
  { velocity = 4.0, multiplier = 3 },
  { velocity = 2.0, multiplier = 2 },
]

[inertia]
enabled = true
friction = 0.85
min_velocity = 0.5
interval = 0.016

[gesture]
two_finger_drag = PLACEHOLDER
drag_speed = PLACEHOLDER
`
