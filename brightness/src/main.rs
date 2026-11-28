//! Ambient-light automatic brightness for the Panasonic CF-SV1.
//!
//! Plasma 6.8 has no built-in auto brightness, so this small daemon reads the
//! ACPI ALS directly. Sensor sampling and backlight rendering are separate:
//! the sensor is read every two seconds, while a smoothstep transition is
//! rendered at 20 Hz. There are no external commands and no D-Bus dependency;
//! DRM DPMS tells us when the screen is actually blanked.

use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant};

const DEFAULT_CONF: &str = "/etc/sv1-autobrightness.conf";

#[derive(Clone, Copy, Debug)]
struct Point {
    lux: f64,
    pct: i32,
}

#[derive(Debug)]
struct Config {
    poll: Duration,
    update: Duration,
    transition: Duration,
    manual_timeout: Duration,
    min_pct: i32,
    max_pct: i32,
    hyst: f64,
    alpha: f64,
    enabled: bool,
    sensor_name: String,
    backlight: PathBuf,
    flag_path: PathBuf,
    curve: Vec<Point>,
}

impl Default for Config {
    fn default() -> Self {
        Self {
            poll: Duration::from_secs(2),
            update: Duration::from_millis(50),
            transition: Duration::from_millis(1500),
            manual_timeout: Duration::from_secs(60),
            min_pct: 12,
            max_pct: 100,
            hyst: 1.0,
            alpha: 0.35,
            enabled: true,
            sensor_name: "acpi-als".into(),
            backlight: "/sys/class/backlight/intel_backlight".into(),
            flag_path: "/tmp/sv1-autobrightness-flag".into(),
            curve: vec![
                Point { lux: 0.0, pct: 12 },
                Point { lux: 5.0, pct: 16 },
                Point { lux: 15.0, pct: 22 },
                Point { lux: 40.0, pct: 30 },
                Point { lux: 100.0, pct: 40 },
                Point { lux: 250.0, pct: 52 },
                Point { lux: 600.0, pct: 68 },
                Point { lux: 1200.0, pct: 85 },
                Point { lux: 2500.0, pct: 100 },
            ],
        }
    }
}

fn trim(s: &str) -> &str {
    s.trim_matches(|c: char| c.is_ascii_whitespace())
}

fn parse_int(s: &str, fallback: i32) -> i32 {
    s.trim().parse().unwrap_or(fallback)
}

fn parse_float(s: &str, fallback: f64) -> f64 {
    s.trim().parse().unwrap_or(fallback)
}

fn parse_curve(s: &str) -> Vec<Point> {
    let mut out = Vec::new();
    for token in s.split_whitespace() {
        let Some((lux, pct)) = token.split_once(':') else {
            continue;
        };
        let (Ok(lux), Ok(pct)) = (lux.parse::<f64>(), pct.parse::<i32>()) else {
            continue;
        };
        if lux >= 0.0 {
            out.push(Point { lux, pct });
        }
    }
    out.sort_by(|a, b| a.lux.partial_cmp(&b.lux).unwrap_or(std::cmp::Ordering::Equal));
    out
}

fn load_config(path: &Path) -> Config {
    let mut c = Config::default();
    let Ok(text) = fs::read_to_string(path) else {
        return c;
    };
    for raw in text.lines() {
        let line = trim(raw);
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some((key, value)) = line.split_once('=') else {
            continue;
        };
        let key = trim(key);
        let value = trim(value).trim_matches(|ch| ch == '"' || ch == '\'');
        match key {
            "ENABLED" => c.enabled = value != "0" && !value.eq_ignore_ascii_case("false"),
            "POLL" => c.poll = Duration::from_secs(parse_int(value, c.poll.as_secs() as i32).max(1) as u64),
            "UPDATE_MS" => c.update = Duration::from_millis(parse_int(value, c.update.as_millis() as i32).max(20) as u64),
            "TRANSITION_MS" => c.transition = Duration::from_millis(parse_int(value, c.transition.as_millis() as i32).max(200) as u64),
            "MANUAL_TIMEOUT" => c.manual_timeout = Duration::from_secs(parse_int(value, c.manual_timeout.as_secs() as i32).max(0) as u64),
            "MIN_PERCENT" => c.min_pct = parse_int(value, c.min_pct),
            "MAX_PERCENT" => c.max_pct = parse_int(value, c.max_pct),
            "HYST" => c.hyst = parse_float(value, c.hyst),
            "ALPHA" => c.alpha = parse_float(value, c.alpha),
            "SENSOR" => c.sensor_name = value.to_owned(),
            "BACKLIGHT" => c.backlight = PathBuf::from(value),
            "FLAG" => c.flag_path = PathBuf::from(value),
            "CURVE" => {
                let curve = parse_curve(value);
                if !curve.is_empty() {
                    c.curve = curve;
                }
            }
            // STEP and RATE are legacy settings, intentionally ignored.
            _ => {}
        }
    }
    c.min_pct = c.min_pct.clamp(1, 100);
    c.max_pct = c.max_pct.clamp(c.min_pct, 100);
    c.hyst = c.hyst.max(0.0);
    c.alpha = if c.alpha > 0.0 && c.alpha <= 1.0 { c.alpha } else { 0.35 };
    if c.curve.is_empty() {
        c.curve = Config::default().curve;
    }
    c
}

fn read_int(path: &Path) -> io::Result<i64> {
    fs::read_to_string(path)?.trim().parse::<i64>().map_err(|_| {
        io::Error::new(io::ErrorKind::InvalidData, "invalid integer")
    })
}

fn find_sensor(name: &str) -> io::Result<PathBuf> {
    for entry in fs::read_dir("/sys/bus/iio/devices")? {
        let entry = entry?;
        if !entry.file_name().to_string_lossy().starts_with("iio:device") {
            continue;
        }
        let dir = entry.path();
        if fs::read_to_string(dir.join("name"))
            .map(|s| trim(&s) == name)
            .unwrap_or(false)
        {
            return Ok(dir);
        }
    }
    Err(io::Error::new(io::ErrorKind::NotFound, "ambient light sensor not found"))
}

fn find_backlight(preferred: &Path) -> io::Result<PathBuf> {
    if preferred.join("brightness").exists() {
        return Ok(preferred.to_path_buf());
    }
    for entry in fs::read_dir("/sys/class/backlight")? {
        let dir = entry?.path();
        if dir.join("brightness").exists() {
            return Ok(dir);
        }
    }
    Err(io::Error::new(io::ErrorKind::NotFound, "backlight not found"))
}

/// A dimmed panel still reports DPMS `On` and is caught by manual-override
/// detection. When every connected output is `Off`, the screen is blanked and
/// the daemon must not write anything.
fn screen_idle() -> bool {
    let Ok(entries) = fs::read_dir("/sys/class/drm") else {
        return false;
    };
    let mut connected = false;
    for entry in entries.flatten() {
        let name = entry.file_name();
        let name = name.to_string_lossy();
        if !name.starts_with("card") || !name.contains('-') {
            continue;
        }
        if fs::read_to_string(entry.path().join("status"))
            .map(|s| trim(&s) != "connected")
            .unwrap_or(true)
        {
            continue;
        }
        connected = true;
        if fs::read_to_string(entry.path().join("dpms"))
            .map(|s| trim(&s).eq_ignore_ascii_case("On"))
            .unwrap_or(false)
        {
            return false;
        }
    }
    connected
}

#[derive(Default)]
struct FlagState {
    present: bool,
    enabled: bool,
    min_pct: i32,
    max_pct: i32,
}

fn read_flag(path: &Path, defaults: &Config) -> FlagState {
    let mut st = FlagState {
        min_pct: defaults.min_pct,
        max_pct: defaults.max_pct,
        ..FlagState::default()
    };
    let Ok(text) = fs::read_to_string(path) else {
        return st;
    };
    st.present = true;
    for raw in text.lines() {
        let Some((key, value)) = raw.split_once('=') else {
            continue;
        };
        match trim(key) {
            "enabled" => st.enabled = trim(value) == "true",
            "min" => st.min_pct = parse_int(value, st.min_pct),
            "max" => st.max_pct = parse_int(value, st.max_pct),
            _ => {}
        }
    }
    st
}

fn curve_pct(c: &Config, lux: f64) -> i32 {
    let l = (lux + 1.0).log10();
    let first = (c.curve[0].lux + 1.0).log10();
    if l <= first {
        return c.curve[0].pct;
    }
    for pair in c.curve.windows(2) {
        let a = (pair[0].lux + 1.0).log10();
        let b = (pair[1].lux + 1.0).log10();
        if l <= b {
            let f = (l - a) / (b - a);
            return (pair[0].pct as f64 + f * (pair[1].pct - pair[0].pct) as f64).round() as i32;
        }
    }
    c.curve.last().unwrap().pct
}

fn main() {
    let mut args = std::env::args().skip(1);
    let conf = match (args.next(), args.next()) {
        (Some(flag), Some(path)) if flag == "-config" => path,
        _ => DEFAULT_CONF.to_owned(),
    };
    let c = load_config(Path::new(&conf));

    eprintln!(
        "sv1-autobrightness(Rust): sample={}s update={}ms transition={}ms min={}% max={}%",
        c.poll.as_secs(), c.update.as_millis(), c.transition.as_millis(), c.min_pct, c.max_pct
    );

    let mut sensor = find_sensor(&c.sensor_name).ok();
    let mut backlight = find_backlight(&c.backlight).ok();
    if sensor.is_none() {
        eprintln!("ambient light sensor not found; retrying");
    }
    if backlight.is_none() {
        eprintln!("backlight not found; retrying");
    }

    let mut max_bright = 0i64;
    let mut last_raw = -1i64;
    let mut last_pct = -1.0f64;
    let mut smooth: Option<f64> = None;
    let mut paused_until: Option<Instant> = None;
    let mut is_idle = false;
    let mut enabled = c.enabled;

    let mut target = -1i32;
    let mut has_target = false;
    let mut trans_from = 0.0f64;
    let mut trans_to = 0i32;
    let mut trans_start = Instant::now();
    let mut next_sensor = Instant::now() + c.poll;

    loop {
        std::thread::sleep(c.update);
        let now = Instant::now();
        let sensor_sample = now >= next_sensor;
        if sensor_sample {
            next_sensor = now + c.poll;
        }

        if sensor.is_none() {
            sensor = find_sensor(&c.sensor_name).ok();
            if sensor.is_none() {
                continue;
            }
            eprintln!("ambient light sensor: {}", sensor.as_ref().unwrap().display());
        }
        if backlight.is_none() {
            backlight = find_backlight(&c.backlight).ok();
            if backlight.is_none() {
                continue;
            }
            eprintln!("backlight: {}", backlight.as_ref().unwrap().display());
        }
        if max_bright == 0 {
            match read_int(&backlight.as_ref().unwrap().join("max_brightness")) {
                Ok(n) if n > 0 => {
                    max_bright = n;
                    eprintln!("max_brightness: {n}");
                }
                _ => continue,
            }
        }

        let brightness_path = backlight.as_ref().unwrap().join("brightness");
        let actual = match read_int(&brightness_path) {
            Ok(n) => n,
            Err(_) => continue,
        };

        if last_raw >= 0 && (actual - last_raw).abs() > max_bright / 100 {
            eprintln!("brightness changed externally ({last_raw} -> {actual}); pausing {}s", c.manual_timeout.as_secs());
            paused_until = Some(now + c.manual_timeout);
            last_raw = actual;
            last_pct = actual as f64 * 100.0 / max_bright as f64;
            target = -1;
            has_target = false;
        }
        if paused_until.map(|until| now < until).unwrap_or(false) {
            continue;
        }

        if sensor_sample {
            let st = read_flag(&c.flag_path, &c);
            enabled = c.enabled;
            let mut min_pct = c.min_pct;
            let mut max_pct = c.max_pct;
            if st.present {
                enabled = st.enabled;
                if (1..=100).contains(&st.min_pct) {
                    min_pct = st.min_pct;
                }
                if (1..=100).contains(&st.max_pct) {
                    max_pct = st.max_pct;
                }
                max_pct = max_pct.max(min_pct);
            }

            is_idle = screen_idle();
            if is_idle || !enabled {
                last_raw = actual;
                last_pct = -1.0;
                target = -1;
                has_target = false;
                continue;
            }

            let lux = match read_int(&sensor.as_ref().unwrap().join("in_illuminance_raw")) {
                Ok(n) => n.max(0) as f64,
                Err(_) => continue,
            };
            let l = (lux + 1.0).log10();
            smooth = Some(match smooth {
                Some(previous) => c.alpha * l + (1.0 - c.alpha) * previous,
                None => l,
            });

            let mut next_target = curve_pct(&c, 10f64.powf(smooth.unwrap()) - 1.0);
            next_target = next_target.clamp(min_pct, max_pct);
            if next_target == target {
                continue;
            }
            if last_pct < 0.0 {
                last_pct = (actual as f64 * 100.0 / max_bright as f64).max(1.0);
            }
            if (next_target as f64 - last_pct).abs() < c.hyst {
                target = next_target;
                has_target = false;
                continue;
            }
            trans_from = last_pct;
            trans_to = next_target;
            trans_start = now;
            target = next_target;
            has_target = true;
        }

        if !enabled || is_idle || !has_target {
            continue;
        }

        let t = (now.saturating_duration_since(trans_start).as_secs_f64()
            / c.transition.as_secs_f64())
            .clamp(0.0, 1.0);
        let eased = t * t * (3.0 - 2.0 * t);
        let pct = trans_from + (trans_to as f64 - trans_from) * eased;
        let raw = (max_bright as f64 * pct / 100.0).round() as i64;
        let raw = raw.max(1);
        if raw == last_raw {
            continue;
        }
        if let Err(err) = fs::write(&brightness_path, raw.to_string()) {
            eprintln!("write brightness {raw}: {err}");
            continue;
        }
        last_raw = raw;
        last_pct = pct;
    }
}
