//! Seed the SV1 speaker preset on first run, then start EasyEffects as a
//! headless GApplication service with that preset loaded.

use std::env;
use std::fs;
use std::os::unix::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::Command;

const PRESET: &str = "SV1-Internal-Speakers.json";
const SYSTEM_PRESET: &str = "/usr/share/easyeffects/output/sv1-setup/SV1-Internal-Speakers.json";

fn main() {
    let Some(home) = env::var_os("HOME").map(PathBuf::from) else {
        eprintln!("sv1-easyeffects: HOME is not set");
        std::process::exit(1);
    };
    let dir = home.join(".config/easyeffects/output");
    let target = dir.join(PRESET);
    if !target.exists() {
        if let Err(err) = fs::create_dir_all(&dir) {
            eprintln!("sv1-easyeffects: create {}: {err}", dir.display());
            std::process::exit(1);
        }
        if let Err(err) = fs::copy(Path::new(SYSTEM_PRESET), &target) {
            eprintln!("sv1-easyeffects: copy preset: {err}");
            std::process::exit(1);
        }
    }

    let error = Command::new("easyeffects")
        .args(["--gapplication-service", "--load-preset", "SV1-Internal-Speakers"])
        .exec();
    eprintln!("sv1-easyeffects: exec easyeffects: {error}");
    std::process::exit(1);
}
