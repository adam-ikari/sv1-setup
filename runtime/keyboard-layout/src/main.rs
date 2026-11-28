//! Apply the KCM's internal-keyboard toggle to the root-side remapper service.

use std::fs;
use std::process::{Command, ExitCode};

const FLAG: &str = "/tmp/sv1-jp106-flag";

fn run(program: &str, args: &[&str]) -> bool {
    Command::new(program)
        .args(args)
        .status()
        .map(|status| status.success())
        .unwrap_or(false)
}

fn systemctl(args: &[&str]) -> bool {
    run("systemctl", args)
}

fn main() -> ExitCode {
    let Ok(text) = fs::read_to_string(FLAG) else {
        return ExitCode::SUCCESS;
    };

    // One-time migration from the old hwdb keycode rewrite.
    let stale_hwdb = std::path::Path::new("/etc/udev/hwdb.d/99-sv1-jp106.hwdb");
    if stale_hwdb.exists() {
        if fs::remove_file(stale_hwdb).is_err() || !run("systemd-hwdb", &["update"]) {
            return ExitCode::FAILURE;
        }
    }

    let first = text.lines().next().unwrap_or("");
    let ok = if first == "true" {
        systemctl(&["unmask", "jp106-remap.service"])
            && systemctl(&["enable", "jp106-remap.service"])
            && systemctl(&["restart", "jp106-remap.service"])
    } else {
        systemctl(&["stop", "jp106-remap.service"])
            && systemctl(&["mask", "jp106-remap.service"])
    };
    if ok {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}
