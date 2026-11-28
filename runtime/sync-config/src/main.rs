//! Translate KDE KCM settings into wheelpad's TOML and feed the internal
//! keyboard toggle to the root-side service. This is the Rust replacement for
//! the former Go helper; its text semantics intentionally match the old tool.

use std::collections::HashMap;
use std::env;
use std::fs;
use std::path::{Path, PathBuf};
use std::process::Command;

const FLAG: &str = "/tmp/sv1-jp106-flag";

const DEFAULT_TOML: &str = r#"[device]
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
"#;

fn main() {
    let Some(home) = env::var_os("HOME").map(PathBuf::from) else {
        return;
    };
    let rc = home.join(".config/sv1touchpadrc");
    let Ok(vals) = read_ini(&rc) else {
        return;
    };

    let sensitivity = parse_int(vals.get("Sensitivity"), 55).clamp(0, 100);
    let drag_speed_raw = parse_int(vals.get("DragSpeed"), 50).max(0);
    let two_finger_drag = match vals.get("TwoFingerDrag").map(String::as_str) {
        Some("true") => "true",
        Some("false") => "false",
        _ => "true",
    };
    let jp106 = match vals.get("Jp106Keyboard").map(String::as_str) {
        Some("true") => "true",
        Some("false") => "false",
        _ => "false",
    };
    let radians = (30.0 - 0.26 * sensitivity as f64) * std::f64::consts::PI / 180.0;
    let speed = (drag_speed_raw as f64 / 50.0).max(0.2);
    let radians = format!("{radians:.3}");
    let speed = format!("{speed:.2}");

    let toml = home.join(".config/wheelpad/config.toml");
    match update_toml(&toml, &radians, two_finger_drag, &speed) {
        Ok(true) => {
            let _ = Command::new("systemctl")
                .args(["--user", "restart", "wheelpad.service"])
                .status();
        }
        Ok(false) => {}
        Err(err) => {
            eprintln!("sv1-sync-config: {err}");
            return;
        }
    }

    let flag = env::var_os("SV1_JP106_FLAG").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(FLAG));
    let old = fs::read_to_string(&flag).unwrap_or_default();
    if old.trim() != jp106 {
        let _ = fs::write(&flag, format!("{jp106}\n"));
    }
}

fn read_ini(path: &Path) -> std::io::Result<HashMap<String, String>> {
    let text = fs::read_to_string(path)?;
    let mut out = HashMap::new();
    for raw in text.lines() {
        let line = raw.trim();
        if line.is_empty() || line.starts_with('#') || line.starts_with('[') {
            continue;
        }
        let Some((key, value)) = line.split_once('=') else {
            continue;
        };
        out.insert(key.trim().to_owned(), value.trim().to_owned());
    }
    Ok(out)
}

fn parse_int(value: Option<&String>, fallback: i32) -> i32 {
    value
        .and_then(|s| s.trim().parse::<i32>().ok())
        .unwrap_or(fallback)
}

fn update_toml(path: &Path, radians: &str, drag: &str, speed: &str) -> std::io::Result<bool> {
    let old = match fs::read_to_string(path) {
        Ok(text) => text,
        Err(err) if err.kind() == std::io::ErrorKind::NotFound => String::new(),
        Err(err) => return Err(err),
    };

    let mut lines: Vec<String> = if old.is_empty() {
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent)?;
        }
        DEFAULT_TOML
            .trim_end_matches('\n')
            .lines()
            .map(str::to_owned)
            .collect()
    } else {
        old.trim_end_matches('\n')
            .lines()
            .map(str::to_owned)
            .collect()
    };

    let mut has_gesture = false;
    let mut has_drag = false;
    for line in &mut lines {
        let trimmed = line.trim();
        if trimmed.starts_with("[gesture]") {
            has_gesture = true;
        }
        if line.starts_with("drag_speed") {
            has_drag = true;
        }
        let key = line.split_once('=').map(|(k, _)| k.trim()).unwrap_or(trimmed);
        match key {
            "sensitivity" => *line = format!("sensitivity = {radians}"),
            "two_finger_drag" => *line = format!("two_finger_drag = {drag}"),
            "drag_speed" => *line = format!("drag_speed = {speed}"),
            _ => {}
        }
    }

    if !has_gesture {
        lines.extend([
            String::new(),
            "[gesture]".to_owned(),
            format!("two_finger_drag = {drag}"),
            format!("drag_speed = {speed}"),
        ]);
    } else if !has_drag {
        if let Some(index) = lines.iter().position(|line| line.starts_with("two_finger_drag")) {
            lines.insert(index + 1, format!("drag_speed = {speed}"));
        }
    }

    let new_content = format!("{}\n", lines.join("\n"));
    if new_content == old {
        return Ok(false);
    }
    fs::write(path, new_content)?;
    Ok(true)
}
