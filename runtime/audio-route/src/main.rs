//! sv1-audio-route - gate the SV1 speaker EQ to the internal speaker.
//!
//! The WirePlumber smart filter is created disabled.  This helper looks at the
//! default sink's active route and only enables it when the route is the
//! internal speaker; headphones, HDMI, Bluetooth and USB stay untouched.
//! It is called by the config path unit and by a WirePlumber route hook, so it
//! never polls.

use serde_json::Value;
use std::env;
use std::fs;
use std::path::PathBuf;
use std::process::{Command, ExitCode};

const FILTER_NAME: &str = "filter.sink.sv1-speaker-eq";
const SETTINGS_TOOL: &str = "/usr/libexec/sv1-settings";

#[derive(Debug, PartialEq, Eq)]
enum Decision {
    Enable,
    Disable(&'static str),
}

fn decide(enabled: bool, route: &str) -> Decision {
    if !enabled {
        return Decision::Disable("开关已关闭");
    }
    let route = route.to_lowercase();
    if route.contains("headphone")
        || route.contains("headset")
        || route.contains("hdmi")
        || route.contains("line out")
    {
        return Decision::Disable("当前输出不是内置扬声器");
    }
    if route.contains("speaker") {
        Decision::Enable
    } else {
        Decision::Disable("无法确认是内置扬声器")
    }
}

fn parse_bool(raw: &str) -> bool {
    matches!(raw.trim().to_lowercase().as_str(), "true" | "1" | "yes" | "on")
}

fn default_sink_name(dump: &Value) -> Option<String> {
    for item in dump.as_array()? {
        if item.get("type").and_then(Value::as_str) != Some("PipeWire:Interface:Metadata") {
            continue;
        }
        if item.pointer("/props/metadata.name").and_then(Value::as_str) != Some("default") {
            continue;
        }
        for entry in item.get("metadata").and_then(Value::as_array)? {
            if entry.get("key").and_then(Value::as_str) != Some("default.audio.sink") {
                continue;
            }
            let value = entry.get("value")?;
            if let Some(text) = value.as_str() {
                if let Ok(json) = serde_json::from_str::<Value>(text) {
                    if let Some(name) = json.get("name").and_then(Value::as_str) {
                        return Some(name.to_owned());
                    }
                }
            } else if let Some(name) = value.get("name").and_then(Value::as_str) {
                return Some(name.to_owned());
            }
        }
    }
    None
}

fn sink_node<'a>(dump: &'a Value, name: &str) -> Option<&'a Value> {
    dump.as_array()?.iter().find(|item| {
        item.get("type").and_then(Value::as_str) == Some("PipeWire:Interface:Node")
            && item.pointer("/info/props/node.name").and_then(Value::as_str) == Some(name)
    })
}

fn active_route(dump: &Value, sink: &Value) -> Option<String> {
    // 1) the Route param of the device the sink belongs to is authoritative
    if let Some(device_id) = sink.pointer("/info/props/device.id").and_then(Value::as_u64) {
        if let Some(device) = dump.as_array()?.iter().find(|item| {
            item.get("type").and_then(Value::as_str) == Some("PipeWire:Interface:Device")
                && item.get("id").and_then(Value::as_u64) == Some(device_id)
        }) {
            if let Some(routes) = device.pointer("/info/params/Route").and_then(Value::as_array) {
                for route in routes {
                    if route.get("direction").and_then(Value::as_str) != Some("Output") {
                        continue;
                    }
                    if let Some(description) = route.get("description").and_then(Value::as_str) {
                        return Some(description.to_owned());
                    }
                    if let Some(name) = route.get("name").and_then(Value::as_str) {
                        return Some(name.to_owned());
                    }
                }
            }
        }
    }

    // 2) fall back to the sink's output port names
    let sink_id = sink.get("id").and_then(Value::as_u64)?;
    let mut names = Vec::new();
    for item in dump.as_array()? {
        if item.get("type").and_then(Value::as_str) != Some("PipeWire:Interface:Port") {
            continue;
        }
        if item.pointer("/info/props/node.id").and_then(Value::as_u64) != Some(sink_id) {
            continue;
        }
        if item.pointer("/info/props/port.direction").and_then(Value::as_str) != Some("out") {
            continue;
        }
        if let Some(name) = item.pointer("/info/props/port.name").and_then(Value::as_str) {
            names.push(name.to_owned());
        }
    }
    if names.is_empty() {
        None
    } else {
        Some(names.join(" "))
    }
}

fn filter_id(dump: &Value) -> Option<u64> {
    dump.as_array()?.iter().find_map(|item| {
        if item.get("type").and_then(Value::as_str) != Some("PipeWire:Interface:Node") {
            return None;
        }
        let props = item.pointer("/info/props")?;
        if props.get("node.name").and_then(Value::as_str) != Some(FILTER_NAME)
            || props.get("media.class").and_then(Value::as_str) != Some("Audio/Sink")
        {
            return None;
        }
        item.get("id").and_then(Value::as_u64)
    })
}

fn metadata_args(id: u64, disabled: bool) -> Vec<String> {
    vec![
        "-n".to_owned(),
        "filters".to_owned(),
        id.to_string(),
        "filter.smart.disabled".to_owned(),
        disabled.to_string(),
        "Spa:String:JSON".to_owned(),
    ]
}

fn status_text(decision: &Decision, route: &str, applied: Option<&str>) -> String {
    let base = match decision {
        Decision::Enable => format!("生效: 内置扬声器 ({route})"),
        Decision::Disable(reason) => format!("未生效: {reason} ({route})"),
    };
    match applied {
        Some(note) => format!("{base} · {note}"),
        None => base,
    }
}

fn status_path() -> PathBuf {
    let base = env::var_os("XDG_RUNTIME_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/tmp"));
    base.join("sv1-audio").join("status")
}

fn write_status(text: &str) {
    let path = status_path();
    if let Some(parent) = path.parent() {
        let _ = fs::create_dir_all(parent);
    }
    let _ = fs::write(path, format!("{text}\n"));
}

fn pw_dump() -> Value {
    let output = Command::new("pw-dump").output();
    match output {
        Ok(out) if out.status.success() => serde_json::from_slice(&out.stdout).unwrap_or(Value::Null),
        _ => Value::Null,
    }
}

fn settings_audio_enabled() -> bool {
    Command::new(SETTINGS_TOOL)
        .arg("audio")
        .output()
        .ok()
        .filter(|out| out.status.success())
        .map(|out| parse_bool(&String::from_utf8_lossy(&out.stdout)))
        .unwrap_or(true)
}

fn main() -> ExitCode {
    let mut enabled: Option<bool> = None;
    let mut apply = false;
    let mut dry_run = false;
    let mut quiet = false;

    let args: Vec<String> = env::args().skip(1).collect();
    let mut i = 0;
    while i < args.len() {
        match args[i].as_str() {
            "--enabled" => {
                i += 1;
                match args.get(i) {
                    Some(value) => enabled = Some(parse_bool(value)),
                    None => {
                        eprintln!("sv1-audio-route: --enabled needs a value");
                        return ExitCode::from(2);
                    }
                }
            }
            "--apply" => apply = true,
            "--dry-run" => dry_run = true,
            "--quiet" => quiet = true,
            "--help" | "-h" => {
                println!(
                    "usage: sv1-audio-route [--enabled true|false] [--apply] [--dry-run] [--quiet]\n\
                     \n\
                     Decides whether the SV1 speaker EQ may process the current output.\n\
                     --apply writes filter.smart.disabled through pw-metadata."
                );
                return ExitCode::SUCCESS;
            }
            other => {
                eprintln!("sv1-audio-route: unknown option {other}");
                return ExitCode::from(2);
            }
        }
        i += 1;
    }

    let enabled = enabled.unwrap_or_else(settings_audio_enabled);
    let dump = pw_dump();
    let route = default_sink_name(&dump)
        .and_then(|name| sink_node(&dump, &name).and_then(|sink| active_route(&dump, sink)))
        .unwrap_or_else(|| "unknown".to_owned());
    let decision = decide(enabled, &route);
    let disabled = decision != Decision::Enable;
    let id = filter_id(&dump);

    if !quiet {
        match &decision {
            Decision::Enable => println!("enable  route={route}"),
            Decision::Disable(reason) => println!("disable route={route} reason={reason}"),
        }
    }

    let mut applied: Option<&str> = None;
    if apply && !dry_run {
        match id {
            Some(id) => match Command::new("pw-metadata").args(metadata_args(id, disabled)).status() {
                Ok(status) if status.success() => applied = Some("已应用"),
                Ok(status) => applied = Some(if status.code().is_some() { "应用失败" } else { "应用失败(被信号终止)" }),
                Err(_) => applied = Some("应用失败(pw-metadata 不可用)"),
            },
            None => applied = Some("应用失败(找不到 filter 节点)"),
        }
    }

    let status = status_text(&decision, &route, applied);
    write_status(&status);
    if matches!(applied, Some(note) if note.starts_with("应用失败")) {
        return ExitCode::from(1);
    }

    ExitCode::SUCCESS
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn dump(route: &str) -> Value {
        json!([
            {
                "id": 30,
                "type": "PipeWire:Interface:Metadata",
                "props": { "metadata.name": "default" },
                "metadata": [
                    { "key": "default.audio.sink",
                      "value": "{\"name\":\"alsa_output.pci-0000_00_1f.3.analog-stereo\"}" }
                ]
            },
            {
                "id": 42,
                "type": "PipeWire:Interface:Node",
                "info": { "props": {
                    "node.name": "alsa_output.pci-0000_00_1f.3.analog-stereo",
                    "media.class": "Audio/Sink",
                    "device.id": 41
                } }
            },
            {
                "id": 41,
                "type": "PipeWire:Interface:Device",
                "info": { "params": { "Route": [
                    { "index": 1, "direction": "Output", "description": route }
                ] } }
            },
            {
                "id": 50,
                "type": "PipeWire:Interface:Node",
                "info": { "props": {
                    "node.name": "filter.sink.sv1-speaker-eq",
                    "media.class": "Audio/Sink"
                } }
            }
        ])
    }

    #[test]
    fn speaker_route_enables() {
        assert_eq!(decide(true, "Speaker"), Decision::Enable);
        assert_eq!(decide(true, "internal speaker"), Decision::Enable);
    }

    #[test]
    fn other_routes_disable() {
        assert_eq!(decide(true, "Headphones"), Decision::Disable("当前输出不是内置扬声器"));
        assert_eq!(decide(true, "Headset"), Decision::Disable("当前输出不是内置扬声器"));
        assert_eq!(decide(true, "HDMI / DisplayPort"), Decision::Disable("当前输出不是内置扬声器"));
        assert_eq!(decide(true, "Line Out"), Decision::Disable("当前输出不是内置扬声器"));
        assert_eq!(decide(true, "Bluetooth"), Decision::Disable("无法确认是内置扬声器"));
        assert_eq!(decide(true, "unknown"), Decision::Disable("无法确认是内置扬声器"));
    }

    #[test]
    fn switch_off_wins() {
        assert_eq!(decide(false, "Speaker"), Decision::Disable("开关已关闭"));
        assert_eq!(decide(false, "Headphones"), Decision::Disable("开关已关闭"));
    }

    #[test]
    fn parses_default_sink_and_route() {
        let dump = dump("Speaker");
        let name = default_sink_name(&dump).expect("default sink");
        assert_eq!(name, "alsa_output.pci-0000_00_1f.3.analog-stereo");
        let sink = sink_node(&dump, &name).expect("sink node");
        assert_eq!(active_route(&dump, sink).as_deref(), Some("Speaker"));
    }

    #[test]
    fn falls_back_to_port_names() {
        let dump = json!([
            { "id": 42, "type": "PipeWire:Interface:Node", "info": { "props": {
                "node.name": "sink", "media.class": "Audio/Sink" } } },
            { "id": 43, "type": "PipeWire:Interface:Port", "info": { "props": {
                "node.id": 42, "port.direction": "out", "port.name": "analog-output-speaker" } } }
        ]);
        let sink = sink_node(&dump, "sink").expect("sink");
        assert_eq!(active_route(&dump, sink).as_deref(), Some("analog-output-speaker"));
    }

    #[test]
    fn finds_filter_and_builds_metadata_args() {
        let dump = dump("Speaker");
        assert_eq!(filter_id(&dump), Some(50));
        assert_eq!(
            metadata_args(50, true),
            ["-n", "filters", "50", "filter.smart.disabled", "true", "Spa:String:JSON"]
        );
        assert_eq!(
            metadata_args(50, false),
            ["-n", "filters", "50", "filter.smart.disabled", "false", "Spa:String:JSON"]
        );
    }

    #[test]
    fn status_text_shows_decision_and_apply_result() {
        let on = Decision::Enable;
        assert_eq!(status_text(&on, "Speaker", None), "生效: 内置扬声器 (Speaker)");
        assert_eq!(status_text(&on, "Speaker", Some("已应用")), "生效: 内置扬声器 (Speaker) · 已应用");
        let off = Decision::Disable("当前输出不是内置扬声器");
        assert_eq!(status_text(&off, "Headphones", None), "未生效: 当前输出不是内置扬声器 (Headphones)");
        assert!(status_text(&off, "Headphones", Some("应用失败")).starts_with("未生效"));
    }

    #[test]
    fn no_filter_no_id() {
        let dump = json!([{ "id": 1, "type": "PipeWire:Interface:Node", "info": { "props": {} } }]);
        assert_eq!(filter_id(&dump), None);
    }
}
