//! Generate logind's event-suppression drop-in.
//!
//! Despite the historical "mirror" file name, KDE lid actions are not written
//! to logind. All three lid handlers remain `ignore`; bazzite-power-state
//! arbitrates the session-independent fallback while PowerDevil keeps handling
//! active KDE sessions.

use std::env;
use std::ffi::OsStr;
use std::fs::{self, File, OpenOptions};
use std::io::{self, Write};
use std::os::unix::fs::{OpenOptionsExt, PermissionsExt};
use std::os::unix::io::AsRawFd;
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicU64, Ordering};
use std::time::{SystemTime, UNIX_EPOCH};

const KDE_PATH_MARKER: &str = "/etc/bazzite-power/kde-config.path";
const DEFAULT_KDE_CONFIG: &str = "/root/.config/powerdevilrc";

fn logind_dir() -> PathBuf {
    env::var_os("SV1_LOGIND_CONF_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| PathBuf::from("/etc/systemd/logind.conf.d"))
}

fn main() {
    if let Err(error) = run() {
        eprintln!("sync-kde-to-logind: {error}");
        std::process::exit(1);
    }
}

fn run() -> Result<(), String> {
    let dir = logind_dir();
    let target = dir.join("60-bazzite-kde-mirror.conf");
    let parent = target.parent().ok_or_else(|| "target has no parent directory".to_owned())?;
    fs::create_dir_all(parent).map_err(|error| format!("create {}: {error}", parent.display()))?;
    fs::set_permissions(parent, fs::Permissions::from_mode(0o755))
        .map_err(|error| format!("set permissions on {}: {error}", parent.display()))?;
    let lock = dir.join(".sync-kde-to-logind.lock");
    let _lock = FileLock::acquire(&lock)?;

    let config = KdeConfig::load(&kde_config_path());
    let (contents, ac_action, battery_action) = render_drop_in(&config);
    atomic_write(&target, contents.as_bytes())?;

    println!("wrote {}", target.display());
    println!("  KDE Battery 参考动作: lid -> {}", battery_action.as_str());
    println!("  KDE AC 参考动作:      lid -> {}", ac_action.as_str());
    println!("logind 的三种 HandleLidSwitch 均为 ignore；这里不镜像 KDE 动作。");
    println!("有图形会话时不要 restart systemd-logind；请重启生效。");
    Ok(())
}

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
            // SAFETY: the descriptor remains open and owned by `file`.
            if unsafe { libc::flock(file.as_raw_fd(), libc::LOCK_EX) } == 0 {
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
    if let Ok(directory) = File::open(parent) {
        let _ = directory.sync_all();
    }
    Ok(())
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
        fs::read_to_string(path)
            .map(|contents| Self::parse(&contents))
            .unwrap_or_default()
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
            if !key.is_empty() {
                config.entries.push(IniEntry {
                    section: section.clone(),
                    key: key.to_owned(),
                    value: value.trim().to_owned(),
                });
            }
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

fn profile_action(config: &KdeConfig, profile: &str) -> Action {
    Action::from_lid(
        config.get_i32(&format!("{profile}SuspendAndShutdown"), "LidAction", 1),
        config.get_i32(&format!("{profile}SuspendAndShutdown"), "SleepMode", 1),
    )
}

fn render_drop_in(config: &KdeConfig) -> (String, Action, Action) {
    let ac_lid = config.get_i32("ACSuspendAndShutdown", "LidAction", 1);
    let ac_sleep = config.get_i32("ACSuspendAndShutdown", "SleepMode", 1);
    let battery_lid = config.get_i32("BatterySuspendAndShutdown", "LidAction", 1);
    let battery_sleep = config.get_i32("BatterySuspendAndShutdown", "SleepMode", 1);
    let ac_action = profile_action(config, "AC");
    let battery_action = profile_action(config, "Battery");

    let contents = format!(
        "# 由 sync-kde-to-logind 生成，请勿手工编辑。\n\
         # KDE PowerDevil 动作不会镜像到 logind；下列 KDE 值仅供参考。\n\
         # 合盖事件由 bazzite-power-state 按当前电源、盖和外接屏状态裁决。\n\
         # 修改 KDE 设置后重新运行: sudo sync-kde-to-logind\n\
         #AC LidAction={ac_lid} SleepMode={ac_sleep}\n\
         #Battery LidAction={battery_lid} SleepMode={battery_sleep}\n\
         [Login]\n\
         # logind 不直接执行合盖动作。\n\
         HandleLidSwitch=ignore\n\
         HandleLidSwitchExternalPower=ignore\n\
         HandleLidSwitchDocked=ignore\n\
         HoldoffTimeoutSec=30s\n"
    );
    (contents, ac_action, battery_action)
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
                "sync-kde-to-logind-test-{label}-{}-{timestamp}-{id}",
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

    #[test]
    fn parses_nested_sections_and_uses_kde_defaults() {
        let config = KdeConfig::parse(
            "[AC][SuspendAndShutdown]\nLidAction=2\nSleepMode=2\n\
             [Battery][SuspendAndShutdown]\nLidAction=\nSleepMode=3\n",
        );
        assert_eq!(profile_action(&config, "AC"), Action::Hibernate);
        assert_eq!(profile_action(&config, "Battery"), Action::SuspendThenHibernate);
        assert_eq!(profile_action(&KdeConfig::default(), "AC"), Action::Suspend);
    }

    #[test]
    fn generated_drop_in_always_ignores_all_lid_actions() {
        let config = KdeConfig::parse(
            "[AC][SuspendAndShutdown]\nLidAction=2\nSleepMode=2\n\
             [Battery][SuspendAndShutdown]\nLidAction=8\nSleepMode=1\n",
        );
        let (contents, ac_action, battery_action) = render_drop_in(&config);
        assert_eq!(ac_action, Action::Hibernate);
        assert_eq!(battery_action, Action::None);

        let active: Vec<_> = contents
            .lines()
            .filter(|line| !line.starts_with('#') && !line.trim().is_empty())
            .collect();
        assert_eq!(
            active,
            vec![
                "[Login]",
                "HandleLidSwitch=ignore",
                "HandleLidSwitchExternalPower=ignore",
                "HandleLidSwitchDocked=ignore",
                "HoldoffTimeoutSec=30s",
            ]
        );
        assert!(contents.contains("不会镜像到 logind"));
        assert!(!contents.contains("HandleLidSwitch=hibernate"));
        assert!(!contents.contains("HandleLidSwitch=suspend"));
    }

    #[test]
    fn config_path_priority_is_marker_then_environment_then_root() {
        let directory = TestDir::new("config-path");
        let marker = directory.path().join("kde-config.path");
        let fallback = directory.path().join("root-config");
        fs::write(&marker, "/marked/config\r\n").unwrap();
        assert_eq!(
            resolve_config_path(&marker, Some(OsStr::new("/environment/config")), &fallback),
            PathBuf::from("/marked/config")
        );
        fs::write(&marker, "").unwrap();
        assert_eq!(
            resolve_config_path(&marker, Some(OsStr::new("/environment/config")), &fallback),
            PathBuf::from("/environment/config")
        );
        assert_eq!(resolve_config_path(&marker, None, &fallback), fallback);
    }

    #[test]
    fn atomic_write_replaces_drop_in_without_temporary_files() {
        let directory = TestDir::new("atomic");
        let target = directory.path().join("logind.conf");
        atomic_write(&target, b"first\n").unwrap();
        atomic_write(&target, b"second\n").unwrap();
        assert_eq!(fs::read_to_string(target).unwrap(), "second\n");
        assert_eq!(fs::read_dir(directory.path()).unwrap().count(), 1);
    }
}
