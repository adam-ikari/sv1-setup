//! Re-evaluate the KDE power policy on every udev/acpid event.
//!
//! Events are only hints: the action is decided from the current AC, battery,
//! lid, external-display and PowerDevil-inhibitor state. A single lock covers
//! the whole evaluation so concurrent events cannot apply duplicate actions.

use sha2::{Digest, Sha256};
use std::env;
use std::ffi::OsStr;
use std::fs::{self, File, OpenOptions};
use std::io::{self, Write};
use std::os::unix::fs::OpenOptionsExt;
use std::os::unix::io::AsRawFd;
use std::path::{Path, PathBuf};
use std::process::{Command, Output, Stdio};
use std::sync::atomic::{AtomicU64, Ordering};
use std::thread;
use std::time::{Duration, Instant, SystemTime, UNIX_EPOCH};

const KDE_PATH_MARKER: &str = "/etc/bazzite-power/kde-config.path";
const DEFAULT_KDE_CONFIG: &str = "/root/.config/powerdevilrc";
const SYNC_BINARY: &str = "/usr/local/bin/sync-kde-to-logind";
const POWER_SUPPLY_DIR: &str = "/sys/class/power_supply";
const DRM_DIR: &str = "/sys/class/drm";
const ACPI_LID_DIR: &str = "/proc/acpi/button/lid";
const COMMAND_TIMEOUT: Duration = Duration::from_secs(2);
const SYNC_TIMEOUT: Duration = Duration::from_secs(10);

fn main() {
    if let Err(error) = run() {
        eprintln!("bazzite-power-state: {error}");
        std::process::exit(1);
    }
}

fn state_dir() -> PathBuf {
    env::var_os("SV1_POWER_STATE_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/var/lib/bazzite-power"))
}

fn run() -> Result<(), String> {
    let dir = state_dir();
    fs::create_dir_all(&dir)
        .map_err(|error| format!("create {}: {error}", dir.display()))?;
    let lock = dir.join("power-state.lock");
    let state_file = dir.join("state");
    let _lock = FileLock::acquire(&lock)?;

    let config_path = kde_config_path();
    let config = KdeConfig::load(&config_path);
    sync_config_if_changed(&config_path)?;

    let ac = power_on_ac(Path::new(POWER_SUPPLY_DIR));
    let pct = battery_percent(Path::new(POWER_SUPPLY_DIR));
    let lid = lid_is_closed();
    let external = external_display_count(Path::new(DRM_DIR));
    let kde = kde_owns_lid();
    let evaluation = evaluate(&config, ac, pct, lid, external, kde);

    let previous = read_optional_line(&state_file).unwrap_or_default();
    let mut state_contents = evaluation.signature.clone();
    state_contents.push('\n');
    atomic_write(&state_file, state_contents.as_bytes())?;

    if previous == evaluation.signature {
        println!("state unchanged, no-op ({})", evaluation.signature);
        return Ok(());
    }

    match evaluation.decision() {
        Decision::NoAction => {
            println!("no action from current state ({})", evaluation.signature);
        }
        Decision::ExternalInhibited => {
            println!(
                "external display present + KDE inhibits lid action, no-op ({})",
                evaluation.signature
            );
        }
        Decision::KdeOwnsLid => {
            println!(
                "KDE owns lid, letting PowerDevil handle ({})",
                evaluation.signature
            );
        }
        Decision::Apply(action) => {
            println!(
                "applying KDE-defined action: {} ({})",
                action.as_str(),
                evaluation.signature
            );
            let status = Command::new("systemctl")
                .arg(action.as_str())
                .status()
                .map_err(|error| format!("run systemctl {}: {error}", action.as_str()))?;
            if !status.success() {
                return Err(format!("systemctl {} failed: {status}", action.as_str()));
            }
        }
    }

    Ok(())
}

/// Serialize udev/acpid invocations, including state writes and systemctl.
struct FileLock {
    file: File,
}

impl FileLock {
    fn acquire(path: &Path) -> Result<Self, String> {
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .create(true)
            .mode(0o644)
            .open(path)
            .map_err(|error| format!("open lock {}: {error}", path.display()))?;

        loop {
            // SAFETY: `file` owns a valid descriptor and remains open for the
            // lifetime of the lock. LOCK_EX blocks until the other holder exits.
            let result = unsafe { libc::flock(file.as_raw_fd(), libc::LOCK_EX) };
            if result == 0 {
                return Ok(Self { file });
            }
            let error = io::Error::last_os_error();
            if error.kind() != io::ErrorKind::Interrupted {
                return Err(format!("lock {}: {error}", path.display()));
            }
        }
    }
}

impl Drop for FileLock {
    fn drop(&mut self) {
        // SAFETY: the descriptor is still owned by `self.file`.
        unsafe {
            libc::flock(self.file.as_raw_fd(), libc::LOCK_UN);
        }
    }
}

static TEMP_COUNTER: AtomicU64 = AtomicU64::new(0);

/// Write in the destination directory and rename, so readers never observe a
/// partially written state/hash/drop-in file.
fn atomic_write(path: &Path, contents: &[u8]) -> Result<(), String> {
    let parent = path
        .parent()
        .ok_or_else(|| format!("{} has no parent directory", path.display()))?;
    let name = path
        .file_name()
        .ok_or_else(|| format!("{} has no file name", path.display()))?
        .to_string_lossy();
    let nonce = TEMP_COUNTER.fetch_add(1, Ordering::Relaxed);
    let timestamp = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_nanos();
    let temporary = parent.join(format!(
        ".{name}.tmp.{}.{timestamp}.{nonce}",
        std::process::id()
    ));

    let write_result = (|| -> io::Result<()> {
        let mut file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .mode(0o644)
            .open(&temporary)?;
        file.write_all(contents)?;
        file.sync_all()?;
        drop(file);
        fs::rename(&temporary, path)
    })();

    if let Err(error) = write_result {
        let _ = fs::remove_file(&temporary);
        return Err(format!("atomically write {}: {error}", path.display()));
    }

    // Persist the rename where the filesystem supports directory fsync.
    if let Ok(directory) = File::open(parent) {
        let _ = directory.sync_all();
    }
    Ok(())
}

fn read_optional_line(path: &Path) -> Option<String> {
    fs::read_to_string(path)
        .ok()
        .map(|text| text.trim_end_matches(&['\r', '\n'][..]).to_owned())
}

fn resolve_config_path(marker: &Path, kde_config: Option<&OsStr>, fallback: &Path) -> PathBuf {
    if let Ok(contents) = fs::read_to_string(marker) {
        let marked_path = contents.trim_end_matches(&['\r', '\n'][..]);
        if !marked_path.is_empty() {
            return PathBuf::from(marked_path);
        }
    }
    if let Some(path) = kde_config.filter(|value| !value.is_empty()) {
        return PathBuf::from(path);
    }
    fallback.to_path_buf()
}

fn kde_config_path() -> PathBuf {
    resolve_config_path(
        Path::new(KDE_PATH_MARKER),
        env::var_os("KDE_CONFIG").as_deref(),
        Path::new(DEFAULT_KDE_CONFIG),
    )
}

#[derive(Debug)]
struct IniEntry {
    section: String,
    key: String,
    value: String,
}

#[derive(Debug, Default)]
struct KdeConfig {
    entries: Vec<IniEntry>,
}

impl KdeConfig {
    fn load(path: &Path) -> Self {
        match fs::read_to_string(path) {
            Ok(contents) => Self::parse(&contents),
            // The shell implementation treats a missing/unreadable file as an
            // empty config and uses KDE's defaults for every lookup.
            Err(_) => Self::default(),
        }
    }

    fn parse(contents: &str) -> Self {
        let mut config = Self::default();
        let mut current_section = None;

        for line in contents.lines() {
            let line = line.trim();
            if line.is_empty() || line.starts_with('#') || line.starts_with(';') {
                continue;
            }
            if line.starts_with('[') {
                current_section = parse_section(line);
                continue;
            }
            let Some((key, value)) = line.split_once('=') else {
                continue;
            };
            let Some(section) = current_section.as_ref() else {
                continue;
            };
            let key = key.trim();
            if key.is_empty() {
                continue;
            }
            config.entries.push(IniEntry {
                section: section.clone(),
                key: key.to_owned(),
                value: value.trim().to_owned(),
            });
        }

        config
    }

    fn get<'a>(&'a self, section: &str, key: &str, default: &'a str) -> &'a str {
        self.entries
            .iter()
            .find(|entry| entry.section == section && entry.key == key)
            .map(|entry| entry.value.as_str())
            .filter(|value| !value.is_empty())
            .unwrap_or(default)
    }

    fn get_i32(&self, section: &str, key: &str, default: i32) -> i32 {
        self.get(section, key, "").parse().unwrap_or(default)
    }
}

/// Parse KConfig's nested `[AC][SuspendAndShutdown]` form as one section.
fn parse_section(line: &str) -> Option<String> {
    let mut rest = line;
    let mut section = String::new();
    while let Some(after_open) = rest.strip_prefix('[') {
        let close = after_open.find(']')?;
        section.push_str(&after_open[..close]);
        rest = &after_open[close + 1..];
    }
    if rest.is_empty() && !section.is_empty() {
        Some(section)
    } else {
        None
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Action {
    Suspend,
    HybridSleep,
    SuspendThenHibernate,
    Hibernate,
    None,
}

impl Action {
    fn from_lid(lid_action: i32, sleep_mode: i32) -> Self {
        match (lid_action, sleep_mode) {
            (1, 2) => Self::HybridSleep,
            (1, 3) => Self::SuspendThenHibernate,
            (1, _) => Self::Suspend,
            (2, _) => Self::Hibernate,
            // Shutdown, lock and screen-off have no session-independent
            // fallback action in the original policy.
            _ => Self::None,
        }
    }

    fn as_str(self) -> &'static str {
        match self {
            Self::Suspend => "suspend",
            Self::HybridSleep => "hybrid-sleep",
            Self::SuspendThenHibernate => "suspend-then-hibernate",
            Self::Hibernate => "hibernate",
            Self::None => "none",
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Profile {
    Ac,
    LowBattery,
    Battery,
}

impl Profile {
    fn current(config: &KdeConfig, ac: bool, pct: u8) -> Self {
        if ac {
            Self::Ac
        } else if i32::from(pct) <= config.get_i32("BatteryManagement", "BatteryLowLevel", 10) {
            Self::LowBattery
        } else {
            Self::Battery
        }
    }

    fn section(self) -> &'static str {
        match self {
            Self::Ac => "ACSuspendAndShutdown",
            Self::LowBattery => "LowBatterySuspendAndShutdown",
            Self::Battery => "BatterySuspendAndShutdown",
        }
    }

    fn as_str(self) -> &'static str {
        match self {
            Self::Ac => "AC",
            Self::LowBattery => "LowBattery",
            Self::Battery => "Battery",
        }
    }
}

struct Evaluation {
    signature: String,
    lid_closed: bool,
    external_displays: usize,
    kde_owns_lid: bool,
    action: Action,
    inhibit: String,
}

impl Evaluation {
    fn decision(&self) -> Decision {
        if !self.lid_closed || self.action == Action::None {
            Decision::NoAction
        } else if self.external_displays > 0 && self.inhibit == "true" {
            Decision::ExternalInhibited
        } else if self.external_displays == 0 && self.kde_owns_lid {
            Decision::KdeOwnsLid
        } else {
            Decision::Apply(self.action)
        }
    }
}

#[derive(Debug, Eq, PartialEq)]
enum Decision {
    NoAction,
    ExternalInhibited,
    KdeOwnsLid,
    Apply(Action),
}

fn evaluate(
    config: &KdeConfig,
    ac: bool,
    pct: u8,
    lid_closed: bool,
    external_displays: usize,
    kde_owns_lid: bool,
) -> Evaluation {
    let profile = Profile::current(config, ac, pct);
    let action = Action::from_lid(
        config.get_i32(profile.section(), "LidAction", 1),
        config.get_i32(profile.section(), "SleepMode", 1),
    );
    let inhibit = config
        .get(
            profile.section(),
            "InhibitLidActionWhenExternalMonitorPresent",
            "true",
        )
        .to_owned();
    let signature = format!(
        "ac={} pct={pct} lid={} ext={external_displays} kde={} profile={} action={} inhibit={inhibit}",
        u8::from(ac),
        u8::from(lid_closed),
        u8::from(kde_owns_lid),
        profile.as_str(),
        action.as_str(),
    );

    Evaluation {
        signature,
        lid_closed,
        external_displays,
        kde_owns_lid,
        action,
        inhibit,
    }
}

fn sorted_entries(path: &Path) -> Vec<PathBuf> {
    let Ok(entries) = fs::read_dir(path) else {
        return Vec::new();
    };
    let mut paths: Vec<_> = entries.filter_map(|entry| entry.ok().map(|entry| entry.path())).collect();
    paths.sort();
    paths
}

fn read_trimmed(path: &Path) -> Option<String> {
    fs::read_to_string(path).ok().map(|text| text.trim().to_owned())
}

fn power_on_ac(root: &Path) -> bool {
    sorted_entries(root).iter().any(|supply| {
        read_trimmed(&supply.join("type")).as_deref() == Some("Mains")
            && read_trimmed(&supply.join("online")).as_deref() == Some("1")
    })
}

fn battery_percent(root: &Path) -> u8 {
    for supply in sorted_entries(root) {
        if read_trimmed(&supply.join("type")).as_deref() != Some("Battery") {
            continue;
        }
        if let Some(percent) = read_trimmed(&supply.join("capacity")).and_then(|value| value.parse().ok()) {
            return percent;
        }
    }
    100
}

fn external_display_count(root: &Path) -> usize {
    // /sys/class/drm exposes connectors as top-level `cardN-<type>-<index>`
    // entries (e.g. card1-eDP-1), both as class symlinks and inside the card
    // device directory. Check the interface after the `cardN-` prefix so the
    // internal panel is not miscounted as an external display.
    sorted_entries(root)
        .iter()
        .filter(|connector| {
            let Some(name) = connector.file_name().and_then(OsStr::to_str) else {
                return false;
            };
            let Some((card, interface)) = name.split_once('-') else {
                return false;
            };
            card.starts_with("card")
                && !interface.is_empty()
                && !interface.starts_with("eDP")
                && !interface.starts_with("LVDS")
                && !interface.starts_with("DSI")
        })
        .filter(|connector| read_trimmed(&connector.join("status")).as_deref() == Some("connected"))
        .count()
}

fn run_with_timeout(program: &str, args: &[&str], timeout: Duration) -> Result<Output, String> {
    let mut child = Command::new(program)
        .args(args)
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|error| format!("start {program}: {error}"))?;
    let started = Instant::now();

    loop {
        match child.try_wait() {
            Ok(Some(_)) => {
                return child
                    .wait_with_output()
                    .map_err(|error| format!("collect {program} output: {error}"));
            }
            Ok(None) => {}
            Err(error) => return Err(format!("wait for {program}: {error}")),
        }

        if started.elapsed() >= timeout {
            let _ = child.kill();
            let _ = child.wait();
            return Err(format!(
                "{program} timed out after {} ms",
                timeout.as_millis()
            ));
        }
        thread::sleep(Duration::from_millis(20));
    }
}

fn parse_busctl_bool(output: &[u8]) -> Result<bool, String> {
    let text = String::from_utf8_lossy(output);
    for token in text.split_whitespace() {
        match token {
            "true" => return Ok(true),
            "false" => return Ok(false),
            _ => {}
        }
    }
    Err(format!("unexpected LidClosed value: {}", text.trim()))
}

fn query_logind_lid_closed() -> Result<bool, String> {
    let output = run_with_timeout(
        "busctl",
        &[
            "get-property",
            "org.freedesktop.login1",
            "/org/freedesktop/login1",
            "org.freedesktop.login1.Manager",
            "LidClosed",
        ],
        COMMAND_TIMEOUT,
    )?;
    if !output.status.success() {
        return Err(format!(
            "busctl LidClosed failed: {}",
            String::from_utf8_lossy(&output.stderr).trim()
        ));
    }
    parse_busctl_bool(&output.stdout)
}

fn acpi_lid_closed(root: &Path) -> bool {
    sorted_entries(root).iter().any(|lid| {
        read_trimmed(&lid.join("state"))
            .map(|state| state.to_ascii_lowercase().contains("closed"))
            .unwrap_or(false)
    })
}

fn lid_is_closed() -> bool {
    match query_logind_lid_closed() {
        Ok(closed) => closed,
        Err(error) => {
            eprintln!("logind lid query failed ({error}); falling back to ACPI");
            acpi_lid_closed(Path::new(ACPI_LID_DIR))
        }
    }
}

fn parse_inhibitor_owners(output: &[u8]) -> bool {
    String::from_utf8_lossy(output).lines().any(|line| {
        line.split_once("PowerDevil")
            .map(|(_, after)| after.contains("handle-lid-switch"))
            .unwrap_or(false)
    })
}

fn kde_owns_lid() -> bool {
    let Ok(output) = run_with_timeout(
        "systemd-inhibit",
        &["--list", "--no-legend"],
        COMMAND_TIMEOUT,
    ) else {
        return false;
    };
    output.status.success() && parse_inhibitor_owners(&output.stdout)
}

fn sha256_file(path: &Path) -> Result<String, String> {
    let contents = fs::read(path).map_err(|error| format!("read {}: {error}", path.display()))?;
    let digest = Sha256::digest(contents);
    let mut hash = String::with_capacity(64);
    for byte in digest {
        use std::fmt::Write as _;
        write!(&mut hash, "{byte:02x}").expect("writing to a String cannot fail");
    }
    Ok(hash)
}

fn sync_config_if_changed(config_path: &Path) -> Result<(), String> {
    let Ok(hash) = sha256_file(config_path) else {
        // No readable KDE config means there is nothing to hash or synchronize.
        return Ok(());
    };
    let hash_file = state_dir().join("kde-config.sha256");
    if read_optional_line(&hash_file).as_deref() == Some(hash.as_str()) {
        return Ok(());
    }

    match run_with_timeout(SYNC_BINARY, &[], SYNC_TIMEOUT) {
        Ok(output) if output.status.success() => {
            let mut line = hash;
            line.push('\n');
            atomic_write(&hash_file, line.as_bytes())?;
        }
        Ok(output) => println!(
            "failed to sync KDE settings to logind: {}",
            String::from_utf8_lossy(&output.stderr).trim()
        ),
        Err(error) => println!("failed to sync KDE settings to logind: {error}"),
    }

    // Do not record the hash after a failed sync: the next event must retry.
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    static TEST_COUNTER: AtomicU64 = AtomicU64::new(0);

    struct TestDir(PathBuf);

    impl TestDir {
        fn new(label: &str) -> Self {
            let id = TEST_COUNTER.fetch_add(1, Ordering::Relaxed);
            let timestamp = SystemTime::now()
                .duration_since(UNIX_EPOCH)
                .unwrap_or_default()
                .as_nanos();
            let path = env::temp_dir().join(format!(
                "bazzite-power-state-test-{label}-{}-{timestamp}-{id}",
                std::process::id()
            ));
            fs::create_dir(&path).unwrap();
            Self(path)
        }

        fn path(&self) -> &Path {
            &self.0
        }
    }

    impl Drop for TestDir {
        fn drop(&mut self) {
            let _ = fs::remove_dir_all(&self.0);
        }
    }

    fn put(path: &Path, contents: &str) {
        fs::create_dir_all(path.parent().unwrap()).unwrap();
        fs::write(path, contents).unwrap();
    }

    #[test]
    fn parses_nested_kde_sections_and_defaults() {
        let config = KdeConfig::parse(
            "[AC][SuspendAndShutdown]\n\
             LidAction=\n\
             LidAction=2\n\
             SleepMode=3\n\
             [BatteryManagement]\n\
             BatteryLowLevel=15\n",
        );
        assert_eq!(config.get_i32("ACSuspendAndShutdown", "LidAction", 1), 1);
        assert_eq!(config.get_i32("ACSuspendAndShutdown", "SleepMode", 1), 3);
        assert_eq!(config.get_i32("BatteryManagement", "BatteryLowLevel", 10), 15);
        assert_eq!(
            config.get(
                "ACSuspendAndShutdown",
                "InhibitLidActionWhenExternalMonitorPresent",
                "true"
            ),
            "true"
        );
    }

    #[test]
    fn maps_kde_lid_actions() {
        assert_eq!(Action::from_lid(1, 1), Action::Suspend);
        assert_eq!(Action::from_lid(1, 2), Action::HybridSleep);
        assert_eq!(Action::from_lid(1, 3), Action::SuspendThenHibernate);
        assert_eq!(Action::from_lid(2, 1), Action::Hibernate);
        for lid in [0, 8, 16, 32, 64] {
            assert_eq!(Action::from_lid(lid, 2), Action::None);
        }
    }

    #[test]
    fn selects_ac_low_battery_and_battery_profiles() {
        let config = KdeConfig::parse("[BatteryManagement]\nBatteryLowLevel=10\n");
        assert_eq!(Profile::current(&config, true, 1), Profile::Ac);
        assert_eq!(Profile::current(&config, false, 10), Profile::LowBattery);
        assert_eq!(Profile::current(&config, false, 11), Profile::Battery);
    }

    #[test]
    fn preserves_signature_and_action_precedence() {
        let config = KdeConfig::parse(
            "[Battery][SuspendAndShutdown]\n\
             InhibitLidActionWhenExternalMonitorPresent=true\n\
             LidAction=2\n",
        );
        let evaluation = evaluate(&config, false, 80, true, 1, true);
        assert_eq!(
            evaluation.signature,
            "ac=0 pct=80 lid=1 ext=1 kde=1 profile=Battery action=hibernate inhibit=true"
        );
        assert_eq!(evaluation.decision(), Decision::ExternalInhibited);

        let config = KdeConfig::parse(
            "[Battery][SuspendAndShutdown]\n\
             InhibitLidActionWhenExternalMonitorPresent=false\n\
             LidAction=2\n",
        );
        assert_eq!(
            evaluate(&config, false, 80, true, 1, true).decision(),
            Decision::Apply(Action::Hibernate)
        );
        assert_eq!(
            evaluate(&config, false, 80, true, 0, true).decision(),
            Decision::KdeOwnsLid
        );
        assert_eq!(
            evaluate(&config, false, 80, true, 0, false).decision(),
            Decision::Apply(Action::Hibernate)
        );
        assert_eq!(
            evaluate(&config, false, 80, false, 0, false).decision(),
            Decision::NoAction
        );
    }

    #[test]
    fn config_path_priority_is_marker_then_environment_then_root() {
        let directory = TestDir::new("config-path");
        let marker = directory.path().join("kde-config.path");
        let fallback = directory.path().join("root-config");

        put(&marker, "/marked/config\n");
        assert_eq!(
            resolve_config_path(
                &marker,
                Some(OsStr::new("/environment/config")),
                &fallback
            ),
            PathBuf::from("/marked/config")
        );

        put(&marker, "\n");
        assert_eq!(
            resolve_config_path(&marker, Some(OsStr::new("/environment/config")), &fallback),
            PathBuf::from("/environment/config")
        );
        assert_eq!(
            resolve_config_path(&marker, Some(OsStr::new("")), &fallback),
            fallback
        );
    }

    #[test]
    fn parses_busctl_boolean_and_acpi_fallback() {
        assert!(parse_busctl_bool(b"b true\n").unwrap());
        assert!(!parse_busctl_bool(b"b false\n").unwrap());
        assert!(parse_busctl_bool(b"unexpected\n").is_err());

        let directory = TestDir::new("acpi-lid");
        put(&directory.path().join("LID0/state"), "state:      open\n");
        assert!(!acpi_lid_closed(directory.path()));
        put(&directory.path().join("LID0/state"), "state:      CLOSED\n");
        assert!(acpi_lid_closed(directory.path()));
    }

    #[test]
    fn reads_ac_battery_and_external_displays_from_sysfs() {
        let directory = TestDir::new("sysfs");
        let root = directory.path();
        put(&root.join("AC/type"), "Mains\n");
        put(&root.join("AC/online"), "0\n");
        put(&root.join("BAT1/type"), "Battery\n");
        put(&root.join("BAT1/capacity"), "42\n");
        assert!(!power_on_ac(root));
        assert_eq!(battery_percent(root), 42);
        assert_eq!(external_display_count(root), 0);

        put(&root.join("AC/online"), "1\n");
        put(&root.join("card0-eDP-1/status"), "connected\n");
        put(&root.join("card0-DP-1/status"), "connected\n");
        put(&root.join("card1-HDMI-A-1/status"), "disconnected\n");
        assert!(power_on_ac(root));
        assert_eq!(external_display_count(root), 1);

        let empty = TestDir::new("no-battery");
        assert_eq!(battery_percent(empty.path()), 100);
    }

    #[test]
    fn recognizes_only_powerdevils_lid_inhibitor() {
        let output = b"ModemManager sleep delay\nPowerDevil 1000 user 42 org_kde_powerde handle-power-key:handle-lid-switch block\n";
        assert!(parse_inhibitor_owners(output));
        assert!(!parse_inhibitor_owners(
            b"PowerDevil handle-power-key block\nOther handle-lid-switch block\n"
        ));
    }

    #[test]
    fn command_runner_times_out() {
        let error = run_with_timeout("sleep", &["5"], Duration::from_millis(80)).unwrap_err();
        assert!(error.contains("timed out"), "{error}");
    }

    #[test]
    fn hashes_kde_config_as_sha256() {
        let directory = TestDir::new("hash");
        let path = directory.path().join("powerdevilrc");
        put(&path, "abc");
        assert_eq!(
            sha256_file(&path).unwrap(),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
    }

    #[test]
    fn atomic_write_replaces_file_without_leaving_temporary_files() {
        let directory = TestDir::new("atomic");
        let target = directory.path().join("state");
        atomic_write(&target, b"first\n").unwrap();
        atomic_write(&target, b"second\n").unwrap();
        assert_eq!(fs::read_to_string(&target).unwrap(), "second\n");
        assert_eq!(fs::read_dir(directory.path()).unwrap().count(), 1);
    }

    #[test]
    fn file_lock_serializes_concurrent_writers() {
        let directory = TestDir::new("lock");
        let lock_path = directory.path().join("power-state.lock");
        let counter_path = directory.path().join("counter");
        put(&counter_path, "0");

        let workers: Vec<_> = (0..4)
            .map(|_| {
                let lock_path = lock_path.clone();
                let counter_path = counter_path.clone();
                thread::spawn(move || {
                    for _ in 0..25 {
                        let _lock = FileLock::acquire(&lock_path).unwrap();
                        let value: u32 = fs::read_to_string(&counter_path)
                            .unwrap()
                            .trim()
                            .parse()
                            .unwrap();
                        thread::yield_now();
                        fs::write(&counter_path, (value + 1).to_string()).unwrap();
                    }
                })
            })
            .collect();
        for worker in workers {
            worker.join().unwrap();
        }
        assert_eq!(fs::read_to_string(counter_path).unwrap(), "100");
    }
}
