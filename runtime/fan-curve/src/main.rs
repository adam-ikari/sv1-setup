//! Temperature-driven fan control for the Panasonic CF-SV1.
//!
//! Power profiles and fan commands use panafanpwrd's Unix socket. In
//! particular, this does not open a D-Bus connection: querying the status
//! endpoint both fixes the old Go client's object-path bug and gives us the
//! same profile that the fan daemon is actually using.

use serde_json::{json, Value};
use std::ffi::c_char;
use std::fs;
use std::io::{self, Read, Write};
use std::os::fd::{AsRawFd, FromRawFd, RawFd};
#[cfg(test)]
use std::os::unix::net::UnixListener;
use std::os::unix::net::UnixStream;
use std::path::{Path, PathBuf};
use std::thread;
use std::time::{Duration, Instant};

const CONFIG_PATH: &str = "/etc/sv1-fan-curve.conf";
const DEFAULT_SOCKET: &str = "/run/panafanpwr/panafanpwr.sock";
const IO_TIMEOUT: Duration = Duration::from_secs(2);
const MAX_RESPONSE_BYTES: usize = 64 * 1024;
const SKIN_ZONES: [&str; 6] = ["acpitz", "SEN1", "SEN2", "SEN3", "SEN4", "SEN6"];

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Profile {
    Balanced,
    Performance,
    PowerSaver,
}

impl Profile {
    fn parse(value: &str) -> Option<Self> {
        match value {
            "balanced" => Some(Self::Balanced),
            "performance" => Some(Self::Performance),
            "power-saver" => Some(Self::PowerSaver),
            _ => None,
        }
    }

    fn curve_profile(self) -> Self {
        match self {
            Self::Performance => Self::Performance,
            Self::Balanced | Self::PowerSaver => Self::Balanced,
        }
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
struct Point {
    temp: i32,
    speed: i32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum ProfileSource {
    /// Ask panafanpwrd, which follows power-profiles-daemon / tuned-ppd.
    Panafanpwr,
    /// Follow TLP: its ACPI platform profile, falling back to AC state.
    Tlp,
}

#[derive(Clone, Debug)]
struct Config {
    poll: u64,
    hyst: i32,
    max_speed: i32,
    quiet_below: i32,
    quiet_speed: i32,
    profile_interval: u64,
    socket: PathBuf,
    profile_source: ProfileSource,
    tlp_platform_profile: PathBuf,
    tlp_power_supply: PathBuf,
    sync_power_mode: bool,
    min_balanced: i32,
    min_performance: i32,
    points_balanced: Vec<Point>,
    points_performance: Vec<Point>,
}

impl Default for Config {
    fn default() -> Self {
        Self {
            poll: 5,
            hyst: 3,
            max_speed: 100,
            quiet_below: 50,
            quiet_speed: 10,
            profile_interval: 3,
            socket: PathBuf::from(DEFAULT_SOCKET),
            profile_source: ProfileSource::Panafanpwr,
            tlp_platform_profile: PathBuf::from("/sys/firmware/acpi/platform_profile"),
            tlp_power_supply: PathBuf::from("/sys/class/power_supply"),
            sync_power_mode: false,
            min_balanced: 10,
            min_performance: 20,
            points_balanced: Vec::new(),
            points_performance: Vec::new(),
        }
    }
}

impl Config {
    fn from_text(text: &str) -> Self {
        let mut config = Self::default();

        for raw in text.lines() {
            let line = raw.trim();
            if line.is_empty() || line.starts_with('#') {
                continue;
            }
            let Some((key, value)) = line.split_once('=') else {
                continue;
            };
            let key = key.trim();
            let value = value.trim().trim_matches(['"', '\'']);

            match key {
                "POLL" => {
                    config.poll = parse_i64(value, config.poll as i64).max(1) as u64;
                }
                "HYST" => config.hyst = parse_i32(value, config.hyst),
                "MAX_SPEED" => config.max_speed = parse_i32(value, config.max_speed),
                "QUIET_BELOW" => config.quiet_below = parse_i32(value, config.quiet_below),
                "QUIET_SPEED" => config.quiet_speed = parse_i32(value, config.quiet_speed),
                "PROFILE_INTERVAL" => {
                    config.profile_interval =
                        parse_i64(value, config.profile_interval as i64).max(1) as u64;
                }
                "PANAFANPWR_SOCKET" => config.socket = PathBuf::from(value),
                "PROFILE_SOURCE" => {
                    config.profile_source = if value == "tlp" {
                        ProfileSource::Tlp
                    } else {
                        ProfileSource::Panafanpwr
                    };
                }
                "TLP_PLATFORM_PROFILE" => config.tlp_platform_profile = PathBuf::from(value),
                "TLP_POWER_SUPPLY" => config.tlp_power_supply = PathBuf::from(value),
                "SYNC_POWER_MODE" => {
                    config.sync_power_mode = parse_i64(value, i64::from(config.sync_power_mode)) != 0;
                }
                "MIN_BALANCED" => config.min_balanced = parse_i32(value, config.min_balanced),
                "MIN_PERFORMANCE" => {
                    config.min_performance = parse_i32(value, config.min_performance);
                }
                "POINTS_BALANCED" => config.points_balanced = parse_points(value),
                "POINTS_PERFORMANCE" => config.points_performance = parse_points(value),
                _ => {}
            }
        }

        config.poll = config.poll.max(1);
        config.profile_interval = config.profile_interval.max(1);
        config
    }

    fn speed_for(&self, profile: Profile, temp: i32) -> i32 {
        let profile = profile.curve_profile();
        let (points, minimum) = match profile {
            Profile::Performance => (&self.points_performance, self.min_performance),
            Profile::Balanced | Profile::PowerSaver => (&self.points_balanced, self.min_balanced),
        };
        let points = if points.is_empty() {
            &self.points_balanced
        } else {
            points
        };

        // This zero fallback is intentional and matches the Go implementation.
        let mut speed = if minimum == 0 {
            self.min_balanced
        } else {
            minimum
        };
        for point in points {
            if temp >= point.temp {
                speed = point.speed;
            }
        }
        speed
    }

    fn curve_speed(&self, profile: Profile, cpu: i32, skin: i32) -> (i32, bool) {
        let temp = cpu.max(skin);
        let quiet = temp < self.quiet_below;
        let mut speed = if quiet {
            self.quiet_speed
        } else {
            self.speed_for(profile, temp)
        };

        if cpu >= 95 {
            speed = 100;
        }
        // The EC accepts only 0..=100. MAX_SPEED is applied last so it also
        // caps the emergency speed, as in the original curve.
        speed = speed.clamp(0, self.max_speed.clamp(0, 100));
        (speed, quiet)
    }
}

fn parse_i32(value: &str, fallback: i32) -> i32 {
    value.parse().unwrap_or(fallback)
}

fn parse_i64(value: &str, fallback: i64) -> i64 {
    value.parse().unwrap_or(fallback)
}

fn parse_points(value: &str) -> Vec<Point> {
    let mut points = Vec::new();
    for field in value.split_whitespace() {
        let Some((temp, speed)) = field.split_once(':') else {
            continue;
        };
        let Ok(temp) = temp.parse::<i32>() else {
            continue;
        };
        let Ok(speed) = speed.parse::<i32>() else {
            continue;
        };
        if temp >= 0 && speed >= 0 {
            points.push(Point { temp, speed });
        }
    }
    points.sort_by_key(|point| point.temp);
    points
}

fn read_temp(path: &Path) -> i32 {
    let Ok(raw) = fs::read_to_string(path) else {
        return 0;
    };
    let Ok(millidegrees) = raw.trim().parse::<i64>() else {
        return 0;
    };
    if millidegrees < 0 {
        return 0;
    }
    i32::try_from(millidegrees / 1000).unwrap_or(i32::MAX)
}

fn max_temp_in_hwmon(root: &Path) -> i32 {
    let Ok(devices) = fs::read_dir(root) else {
        return 0;
    };
    let mut maximum = 0;

    for device in devices.flatten() {
        if !device
            .file_name()
            .to_str()
            .is_some_and(|name| name.starts_with("hwmon"))
        {
            continue;
        }
        let Ok(inputs) = fs::read_dir(device.path()) else {
            continue;
        };
        for input in inputs.flatten() {
            if input
                .file_name()
                .to_str()
                .is_some_and(|name| name.starts_with("temp") && name.ends_with("_input"))
            {
                maximum = maximum.max(read_temp(&input.path()));
            }
        }
    }
    maximum
}

fn cpu_temp() -> i32 {
    max_temp_in_hwmon(Path::new("/sys/devices/platform/coretemp.0/hwmon")).max(max_temp_in_hwmon(
        Path::new("/sys/devices/system/cpu/coretemp.0/hwmon"),
    ))
}

fn skin_temp() -> i32 {
    let Ok(zones) = fs::read_dir("/sys/class/thermal") else {
        return 0;
    };
    let mut maximum = 0;

    for zone in zones.flatten() {
        if !zone
            .file_name()
            .to_str()
            .is_some_and(|name| name.starts_with("thermal_zone"))
        {
            continue;
        }
        let Ok(kind) = fs::read_to_string(zone.path().join("type")) else {
            continue;
        };
        if SKIN_ZONES.contains(&kind.trim()) {
            maximum = maximum.max(read_temp(&zone.path().join("temp")));
        }
    }
    maximum
}

fn should_update_speed(
    speed: i32,
    last_speed: i32,
    temp: i32,
    last_temp: i32,
    quiet: bool,
    last_quiet: bool,
    hyst: i32,
) -> bool {
    speed != last_speed
        && (last_speed < 0
            || quiet != last_quiet
            || temp as i64 >= last_temp as i64 + hyst as i64
            || temp as i64 <= last_temp as i64 - hyst as i64)
}

fn active_profile(socket: &Path) -> io::Result<Profile> {
    let response = socket_request(socket, json!({ "command": "status" }))?;
    let status = checked_response(response, "status")?;
    let raw = status
        .get("system_power_profile")
        .ok_or_else(|| invalid_data("status response is missing system_power_profile"))?;

    match raw {
        Value::Null => Ok(Profile::Balanced),
        Value::String(value) => Profile::parse(value)
            .ok_or_else(|| invalid_data(format!("unknown system_power_profile {value:?}"))),
        _ => Err(invalid_data("system_power_profile is not a string or null")),
    }
}

fn set_fan_speed(socket: &Path, speed: i32) -> io::Result<()> {
    if !(0..=100).contains(&speed) {
        return Err(invalid_data(format!(
            "fan speed {speed} is outside 0..=100"
        )));
    }
    let response = socket_request(socket, json!({ "command": "fan-speed", "value": speed }))?;
    checked_response(response, "fan-override")?;
    Ok(())
}

fn read_trimmed(path: &Path) -> Option<String> {
    fs::read_to_string(path)
        .ok()
        .map(|text| text.trim().to_string())
}

/// True when a mains/USB supply reports online=1.
fn on_ac(power_supply: &Path) -> bool {
    let Ok(entries) = fs::read_dir(power_supply) else {
        return false;
    };
    for entry in entries.flatten() {
        let dir = entry.path();
        let kind = read_trimmed(&dir.join("type")).unwrap_or_default();
        if kind != "Mains" && kind != "USB" {
            continue;
        }
        if read_trimmed(&dir.join("online")).as_deref() == Some("1") {
            return true;
        }
    }
    false
}

/// Map TLP's outputs to our profile. The platform profile is what TLP
/// writes from PLATFORM_PROFILE_ON_AC/BAT/SAV; when the firmware has none we
/// fall back to AC state with TLP's default balanced/low-power choice.
fn tlp_profile(platform_profile: Option<&str>, ac: bool) -> Profile {
    match platform_profile {
        Some("performance") => Profile::Performance,
        Some("balanced") | Some("balanced-performance") => Profile::Balanced,
        Some("low-power") | Some("quiet") | Some("cool") => Profile::PowerSaver,
        _ => {
            if ac {
                Profile::Balanced
            } else {
                Profile::PowerSaver
            }
        }
    }
}

fn tlp_active_profile(config: &Config) -> Profile {
    let platform = read_trimmed(&config.tlp_platform_profile);
    tlp_profile(platform.as_deref(), on_ac(&config.tlp_power_supply))
}

/// The EC power mode to ask panafanpwrd for. Balanced keeps the perf mode
/// (power limits unlocked) like the shipped Bazzite configuration.
fn power_mode_for(profile: Profile) -> &'static str {
    match profile {
        Profile::Performance | Profile::Balanced => "perf",
        Profile::PowerSaver => "eco",
    }
}

fn set_power_mode(socket: &Path, mode: &str) -> io::Result<()> {
    let response = socket_request(socket, json!({ "command": "power-mode", "name": mode }))?;
    checked_response(response, "power-mode")?;
    Ok(())
}

fn checked_response(response: Value, expected_item: &str) -> io::Result<Value> {
    let ok = response
        .get("ok")
        .and_then(Value::as_bool)
        .ok_or_else(|| invalid_data("response is missing boolean ok"))?;
    if !ok {
        return Err(io::Error::other(format!(
            "daemon rejected command: {}",
            response_detail(&response)
        )));
    }

    let item = response
        .get("item")
        .and_then(Value::as_str)
        .ok_or_else(|| invalid_data("response is missing string item"))?;
    if item != expected_item {
        return Err(invalid_data(format!(
            "unexpected response item {item:?}; expected {expected_item:?}"
        )));
    }

    response
        .get("value")
        .cloned()
        .ok_or_else(|| invalid_data("response is missing value"))
}

fn response_detail(response: &Value) -> String {
    if let Some(note) = response.get("note").and_then(Value::as_str) {
        if !note.is_empty() {
            return note.to_owned();
        }
    }
    if let Some(value) = response.get("value").and_then(Value::as_str) {
        if !value.is_empty() {
            return value.to_owned();
        }
    }
    response.to_string()
}

fn socket_request(socket: &Path, command: Value) -> io::Result<Value> {
    socket_request_with_timeout(socket, command, IO_TIMEOUT)
}

fn socket_request_with_timeout(
    socket: &Path,
    command: Value,
    timeout: Duration,
) -> io::Result<Value> {
    let mut request = serde_json::to_vec(&command)
        .map_err(|error| invalid_data(format!("cannot encode request: {error}")))?;
    request.push(b'\n');

    // The stream remains nonblocking. connect, write, and read each get their
    // own full timeout, so a wedged daemon cannot stop the fan controller.
    let stream = connect_with_timeout(socket, timeout)?;
    write_with_timeout(&stream, &request, timeout)?;
    let response = read_response_with_timeout(&stream, timeout)?;
    serde_json::from_slice(&response)
        .map_err(|error| invalid_data(format!("invalid JSON response: {error}")))
}

fn write_with_timeout(
    mut stream: &UnixStream,
    mut bytes: &[u8],
    timeout: Duration,
) -> io::Result<()> {
    let deadline = Instant::now() + timeout;
    while !bytes.is_empty() {
        if Instant::now() >= deadline {
            return Err(timed_out());
        }
        match stream.write(bytes) {
            Ok(0) => return Err(io::ErrorKind::WriteZero.into()),
            Ok(written) => bytes = &bytes[written..],
            Err(error) if error.kind() == io::ErrorKind::Interrupted => {}
            Err(error) if error.kind() == io::ErrorKind::WouldBlock => wait_until(deadline)?,
            Err(error) => return Err(error),
        }
    }
    Ok(())
}

fn read_response_with_timeout(mut stream: &UnixStream, timeout: Duration) -> io::Result<Vec<u8>> {
    let deadline = Instant::now() + timeout;
    let mut response = Vec::with_capacity(1024);
    let mut chunk = [0_u8; 1024];

    loop {
        if Instant::now() >= deadline {
            return Err(timed_out());
        }
        match stream.read(&mut chunk) {
            Ok(0) => {
                if response.is_empty() {
                    return Err(io::ErrorKind::UnexpectedEof.into());
                }
                break;
            }
            Ok(read) => {
                response.extend_from_slice(&chunk[..read]);
                if response.len() > MAX_RESPONSE_BYTES {
                    return Err(invalid_data("socket response is too large"));
                }
                if response.last() == Some(&b'\n') {
                    break;
                }
            }
            Err(error) if error.kind() == io::ErrorKind::Interrupted => {}
            Err(error) if error.kind() == io::ErrorKind::WouldBlock => wait_until(deadline)?,
            Err(error) => return Err(error),
        }
    }
    Ok(response)
}

fn wait_until(deadline: Instant) -> io::Result<()> {
    let remaining = deadline.saturating_duration_since(Instant::now());
    if remaining.is_zero() {
        return Err(timed_out());
    }
    thread::sleep(remaining.min(Duration::from_millis(5)));
    Ok(())
}

fn timed_out() -> io::Error {
    io::Error::new(
        io::ErrorKind::TimedOut,
        "panafanpwr socket operation timed out",
    )
}

fn invalid_data(message: impl Into<String>) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidData, message.into())
}

// std::os::unix::net::UnixStream has connect() but no connect_timeout(). Use a
// nonblocking Linux socket and poll(2), then wrap the fd in the safe std type.
// No extra crate (or C code) is needed in the Alpine build.
#[cfg(target_os = "linux")]
mod unix_connect {
    use super::*;
    use std::mem;
    use std::os::fd::OwnedFd;
    use std::os::unix::ffi::OsStrExt;

    const AF_UNIX: i32 = 1;
    const SOCK_STREAM: i32 = 1;
    const SOCK_NONBLOCK: i32 = 0o4000;
    const SOCK_CLOEXEC: i32 = 0o2_000_000;
    const SOL_SOCKET: i32 = 1;
    const SO_ERROR: i32 = 4;
    const POLLOUT: i16 = 0x004;
    const POLLERR: i16 = 0x008;
    const POLLHUP: i16 = 0x010;
    const POLLNVAL: i16 = 0x020;
    const EINTR: i32 = 4;
    const EAGAIN: i32 = 11;
    const EINPROGRESS: i32 = 115;
    const EALREADY: i32 = 114;

    #[repr(C)]
    struct SockAddrUn {
        sun_family: u16,
        sun_path: [c_char; 108],
    }

    #[repr(C)]
    struct PollFd {
        fd: i32,
        events: i16,
        revents: i16,
    }

    extern "C" {
        fn socket(domain: i32, socket_type: i32, protocol: i32) -> RawFd;
        #[link_name = "connect"]
        fn sys_connect(socket: RawFd, address: *const SockAddrUn, length: u32) -> i32;
        fn poll(fds: *mut PollFd, count: usize, timeout: i32) -> i32;
        fn getsockopt(
            socket: RawFd,
            level: i32,
            option_name: i32,
            option_value: *mut i32,
            option_length: *mut u32,
        ) -> i32;
    }

    pub(super) fn connect(path: &Path, timeout: Duration) -> io::Result<UnixStream> {
        let bytes = path.as_os_str().as_bytes();
        if bytes.is_empty() || bytes.len() >= 108 || bytes.contains(&0) {
            return Err(invalid_data("invalid Unix socket path"));
        }

        let mut address: SockAddrUn = unsafe { mem::zeroed() };
        address.sun_family = AF_UNIX as u16;
        for (destination, source) in address.sun_path.iter_mut().zip(bytes) {
            *destination = *source as c_char;
        }

        let fd = unsafe { socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0) };
        if fd < 0 {
            return Err(io::Error::last_os_error());
        }
        let fd = unsafe { OwnedFd::from_raw_fd(fd) };
        let deadline = Instant::now() + timeout;

        loop {
            if Instant::now() >= deadline {
                return Err(timed_out());
            }
            let result = unsafe {
                sys_connect(
                    fd.as_raw_fd(),
                    &address,
                    mem::size_of::<SockAddrUn>() as u32,
                )
            };
            if result == 0 {
                return Ok(UnixStream::from(fd));
            }

            let error = io::Error::last_os_error();
            match error.raw_os_error() {
                Some(EINTR) => continue,
                Some(EINPROGRESS | EALREADY) => wait_for_connect(fd.as_raw_fd(), deadline)?,
                // Linux returns EAGAIN when a Unix socket's accept queue is
                // full. The nonblocking connect can safely be retried.
                Some(EAGAIN) => wait_until(deadline)?,
                _ => return Err(error),
            }
        }
    }

    fn wait_for_connect(fd: RawFd, deadline: Instant) -> io::Result<()> {
        loop {
            let remaining = deadline.saturating_duration_since(Instant::now());
            if remaining.is_zero() {
                return Err(timed_out());
            }
            let millis = remaining.as_millis().min(i32::MAX as u128);
            let timeout = millis
                .saturating_add(999)
                .div_ceil(1000)
                .min(i32::MAX as u128) as i32;
            let mut descriptor = PollFd {
                fd,
                events: POLLOUT,
                revents: 0,
            };
            let result = unsafe { poll(&mut descriptor, 1, timeout) };
            if result < 0 {
                let error = io::Error::last_os_error();
                if error.raw_os_error() == Some(EINTR) {
                    continue;
                }
                return Err(error);
            }
            if result == 0 {
                return Err(timed_out());
            }
            if descriptor.revents & POLLNVAL != 0 {
                return Err(invalid_data("invalid socket descriptor during connect"));
            }

            let mut error = 0_i32;
            let mut length = mem::size_of::<i32>() as u32;
            let result = unsafe { getsockopt(fd, SOL_SOCKET, SO_ERROR, &mut error, &mut length) };
            if result != 0 {
                return Err(io::Error::last_os_error());
            }
            if error != 0 {
                return Err(io::Error::from_raw_os_error(error));
            }
            if descriptor.revents & POLLHUP != 0 && descriptor.revents & POLLOUT == 0 {
                return Err(io::ErrorKind::ConnectionReset.into());
            }
            if descriptor.revents & (POLLOUT | POLLERR | POLLHUP) == 0 {
                return Err(invalid_data("socket connect returned no readiness event"));
            }
            return Ok(());
        }
    }
}

#[cfg(target_os = "linux")]
fn connect_with_timeout(path: &Path, timeout: Duration) -> io::Result<UnixStream> {
    unix_connect::connect(path, timeout)
}

#[cfg(not(target_os = "linux"))]
fn connect_with_timeout(_path: &Path, _timeout: Duration) -> io::Result<UnixStream> {
    Err(io::Error::new(
        io::ErrorKind::Unsupported,
        "sv1-fan-curve socket timeouts require Linux",
    ))
}

fn main() {
    let config = match fs::read_to_string(CONFIG_PATH) {
        Ok(text) => Config::from_text(&text),
        Err(error) => {
            eprintln!("sv1-fan-curve: cannot read {CONFIG_PATH}: {error}; using defaults");
            Config::default()
        }
    };

    eprintln!(
        "sv1-fan-curve: poll={}s quiet={}C/{}% socket={}",
        config.poll,
        config.quiet_below,
        config.quiet_speed,
        config.socket.display()
    );

    let mut profile = Profile::Balanced;
    let mut power_mode: Option<&'static str> = None;
    let mut profile_age = u64::MAX;
    let mut last_speed = -1_i32;
    let mut last_temp = -999_i32;
    let mut last_quiet = false;

    loop {
        if profile_age >= config.profile_interval {
            match config.profile_source {
                ProfileSource::Panafanpwr => match active_profile(&config.socket) {
                    Ok(value) => profile = value,
                    Err(error) => eprintln!("sv1-fan-curve: power profile: {error}"),
                },
                ProfileSource::Tlp => profile = tlp_active_profile(&config),
            }
            if config.sync_power_mode {
                let wanted = power_mode_for(profile);
                if power_mode != Some(wanted) {
                    match set_power_mode(&config.socket, wanted) {
                        Ok(()) => power_mode = Some(wanted),
                        Err(error) => {
                            eprintln!("sv1-fan-curve: power mode {wanted}: {error}")
                        }
                    }
                }
            }
            profile_age = 0;
        }

        if profile == Profile::PowerSaver {
            // Zero releases the override and restores the firmware's silent
            // curve. Retry until the daemon confirms the command.
            if last_speed != -1 {
                match set_fan_speed(&config.socket, 0) {
                    Ok(()) => last_speed = -1,
                    Err(error) => eprintln!("sv1-fan-curve: fan-speed 0: {error}"),
                }
            }
        } else {
            let cpu = cpu_temp();
            let skin = skin_temp();
            let temp = cpu.max(skin);
            let (speed, quiet) = config.curve_speed(profile, cpu, skin);

            if should_update_speed(
                speed,
                last_speed,
                temp,
                last_temp,
                quiet,
                last_quiet,
                config.hyst,
            ) {
                match set_fan_speed(&config.socket, speed) {
                    Ok(()) => {
                        last_speed = speed;
                        last_temp = temp;
                        last_quiet = quiet;
                    }
                    Err(error) => eprintln!("sv1-fan-curve: fan-speed {speed}: {error}"),
                }
            }
        }

        profile_age = profile_age.saturating_add(1);
        thread::sleep(Duration::from_secs(config.poll));
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::BufRead;
    use std::sync::atomic::{AtomicUsize, Ordering};

    static NEXT_SOCKET: AtomicUsize = AtomicUsize::new(0);

    fn socket_path() -> PathBuf {
        std::env::temp_dir().join(format!(
            "sv1-fan-curve-{}-{}.sock",
            std::process::id(),
            NEXT_SOCKET.fetch_add(1, Ordering::Relaxed)
        ))
    }

    fn read_request(stream: &UnixStream) -> String {
        let mut reader = io::BufReader::new(stream);
        let mut request = String::new();
        reader.read_line(&mut request).unwrap();
        request
    }

    #[test]
    fn config_preserves_keys_defaults_and_quotes() {
        let defaults = Config::from_text("");
        assert_eq!(defaults.poll, 5);
        assert_eq!(defaults.hyst, 3);
        assert_eq!(defaults.max_speed, 100);
        assert_eq!(defaults.quiet_below, 50);
        assert_eq!(defaults.quiet_speed, 10);
        assert_eq!(defaults.profile_interval, 3);
        assert_eq!(defaults.socket, PathBuf::from(DEFAULT_SOCKET));
        assert_eq!(defaults.min_balanced, 10);
        assert_eq!(defaults.min_performance, 20);
        assert!(defaults.points_balanced.is_empty());
        assert!(defaults.points_performance.is_empty());

        let config = Config::from_text(
            r#"
            # comment
            POLL=-1
            HYST=2
            MAX_SPEED=90
            QUIET_BELOW=48
            QUIET_SPEED=8
            PROFILE_INTERVAL=0
            PANAFANPWR_SOCKET='/tmp/test.sock'
            MIN_BALANCED=12
            MIN_PERFORMANCE=24
            POINTS_BALANCED="70:75 50:12 broken 65:-1 60:40"
            POINTS_PERFORMANCE="45:24 55:45"
            UNKNOWN=value
            "#,
        );
        assert_eq!(config.poll, 1);
        assert_eq!(config.hyst, 2);
        assert_eq!(config.max_speed, 90);
        assert_eq!(config.quiet_below, 48);
        assert_eq!(config.quiet_speed, 8);
        assert_eq!(config.profile_interval, 1);
        assert_eq!(config.socket, PathBuf::from("/tmp/test.sock"));
        assert_eq!(config.min_balanced, 12);
        assert_eq!(config.min_performance, 24);
        assert_eq!(
            config.points_balanced,
            vec![
                Point {
                    temp: 50,
                    speed: 12
                },
                Point {
                    temp: 60,
                    speed: 40
                },
                Point {
                    temp: 70,
                    speed: 75
                },
            ]
        );
        assert_eq!(config.points_performance.len(), 2);
    }

    #[test]
    fn tlp_profile_maps_platform_profile_and_ac_state() {
        assert_eq!(tlp_profile(Some("performance"), false), Profile::Performance);
        assert_eq!(tlp_profile(Some("balanced"), true), Profile::Balanced);
        assert_eq!(tlp_profile(Some("low-power"), true), Profile::PowerSaver);
        assert_eq!(tlp_profile(Some("quiet"), true), Profile::PowerSaver);
        assert_eq!(tlp_profile(None, true), Profile::Balanced);
        assert_eq!(tlp_profile(None, false), Profile::PowerSaver);
        assert_eq!(tlp_profile(Some("unknown"), false), Profile::PowerSaver);
    }

    #[test]
    fn tlp_config_keys_are_parsed() {
        let config = Config::from_text(
            r#"
            PROFILE_SOURCE=tlp
            TLP_PLATFORM_PROFILE=/tmp/platform_profile
            TLP_POWER_SUPPLY=/tmp/power_supply
            SYNC_POWER_MODE=1
            "#,
        );
        assert_eq!(config.profile_source, ProfileSource::Tlp);
        assert_eq!(
            config.tlp_platform_profile,
            PathBuf::from("/tmp/platform_profile")
        );
        assert_eq!(config.tlp_power_supply, PathBuf::from("/tmp/power_supply"));
        assert!(config.sync_power_mode);

        let defaults = Config::from_text("");
        assert_eq!(defaults.profile_source, ProfileSource::Panafanpwr);
        assert!(!defaults.sync_power_mode);
    }

    #[test]
    fn tlp_reads_platform_profile_and_ac_state() {
        let dir = std::env::temp_dir().join(format!("sv1-fan-curve-tlp-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(dir.join("power_supply/AC0")).unwrap();
        fs::write(dir.join("platform_profile"), "performance\n").unwrap();
        fs::write(dir.join("power_supply/AC0/type"), "Mains\n").unwrap();
        fs::write(dir.join("power_supply/AC0/online"), "0\n").unwrap();
        let config = Config {
            profile_source: ProfileSource::Tlp,
            tlp_platform_profile: dir.join("platform_profile"),
            tlp_power_supply: dir.join("power_supply"),
            ..Config::default()
        };
        assert_eq!(tlp_active_profile(&config), Profile::Performance);
        fs::write(dir.join("platform_profile"), "low-power\n").unwrap();
        assert_eq!(tlp_active_profile(&config), Profile::PowerSaver);
        fs::remove_file(dir.join("platform_profile")).unwrap();
        fs::write(dir.join("power_supply/AC0/online"), "1\n").unwrap();
        assert_eq!(tlp_active_profile(&config), Profile::Balanced);
        fs::remove_dir_all(&dir).unwrap();
    }

    #[test]
    fn power_mode_follows_profile() {
        assert_eq!(power_mode_for(Profile::Performance), "perf");
        assert_eq!(power_mode_for(Profile::Balanced), "perf");
        assert_eq!(power_mode_for(Profile::PowerSaver), "eco");
    }

    #[test]
    fn curves_include_skin_quiet_emergency_and_max_speed() {
        let config = Config::from_text(
            r#"
            QUIET_BELOW=50
            QUIET_SPEED=10
            MAX_SPEED=100
            MIN_BALANCED=10
            MIN_PERFORMANCE=20
            POINTS_BALANCED="50:10 60:35 70:65"
            POINTS_PERFORMANCE="45:20 60:60 70:88"
            "#,
        );

        assert_eq!(config.curve_speed(Profile::Balanced, 40, 70), (65, false));
        assert_eq!(
            config.curve_speed(Profile::Performance, 40, 70),
            (88, false)
        );
        assert_eq!(config.curve_speed(Profile::Balanced, 49, 10), (10, true));
        assert_eq!(config.curve_speed(Profile::Performance, 49, 10), (10, true));
        assert_eq!(config.curve_speed(Profile::Balanced, 95, 20), (100, false));

        let capped = Config {
            max_speed: 80,
            ..config
        };
        assert_eq!(capped.curve_speed(Profile::Balanced, 95, 20), (80, false));
    }

    #[test]
    fn performance_curve_falls_back_to_balanced_curve() {
        let config = Config::from_text(
            r#"
            MIN_BALANCED=10
            MIN_PERFORMANCE=0
            POINTS_BALANCED="50:10 60:35"
            "#,
        );
        assert_eq!(config.speed_for(Profile::Performance, 40), 10);
        assert_eq!(config.speed_for(Profile::Performance, 60), 35);
    }

    #[test]
    fn hysteresis_requires_temperature_or_quiet_state_change() {
        assert!(should_update_speed(20, 10, 55, 50, false, false, 3));
        assert!(!should_update_speed(20, 10, 52, 50, false, false, 3));
        assert!(should_update_speed(20, 10, 47, 50, false, false, 3));
        assert!(should_update_speed(10, 20, 50, 50, true, false, 3));
        assert!(should_update_speed(10, -1, 50, -999, false, false, 3));
        assert!(!should_update_speed(20, 20, 60, 50, false, false, 3));
    }

    #[test]
    fn responses_require_ok_item_and_value() {
        assert!(checked_response(
            json!({ "ok": false, "item": "status", "note": "denied" }),
            "status"
        )
        .unwrap_err()
        .to_string()
        .contains("denied"));
        assert!(checked_response(json!({ "item": "status", "value": {} }), "status").is_err());
        assert!(checked_response(
            json!({ "ok": true, "item": "fan-override", "value": "20" }),
            "status"
        )
        .is_err());
        assert!(checked_response(json!({ "ok": true, "item": "status" }), "status").is_err());
    }

    #[test]
    fn unix_socket_reads_profile_and_sets_fan_speed() {
        let path = socket_path();
        let listener = UnixListener::bind(&path).unwrap();
        let server = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            let request = read_request(&stream);
            assert_eq!(request, "{\"command\":\"status\"}\n");
            stream
                .write_all(b"{\"ok\":true,\"item\":\"status\",\"value\":{\"system_power_profile\":\"performance\"}}\n")
                .unwrap();

            let (mut stream, _) = listener.accept().unwrap();
            let request = read_request(&stream);
            assert_eq!(request, "{\"command\":\"fan-speed\",\"value\":37}\n");
            stream
                .write_all(
                    b"{\"ok\":true,\"item\":\"fan-override\",\"value\":\"37\",\"note\":\"\"}\n",
                )
                .unwrap();
        });

        assert_eq!(active_profile(&path).unwrap(), Profile::Performance);
        set_fan_speed(&path, 37).unwrap();
        server.join().unwrap();
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn daemon_rejection_is_an_error() {
        let path = socket_path();
        let listener = UnixListener::bind(&path).unwrap();
        let server = thread::spawn(move || {
            let (mut stream, _) = listener.accept().unwrap();
            let _ = read_request(&stream);
            stream
                .write_all(b"{\"ok\":false,\"item\":\"acpi\",\"value\":\"TFN1\",\"note\":\"hardware error\"}\n")
                .unwrap();
        });

        let error = active_profile(&path).unwrap_err();
        assert!(error.to_string().contains("hardware error"));
        server.join().unwrap();
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn socket_read_has_a_deadline() {
        let path = socket_path();
        let listener = UnixListener::bind(&path).unwrap();
        let server = thread::spawn(move || {
            let (stream, _) = listener.accept().unwrap();
            let _ = read_request(&stream);
            thread::sleep(Duration::from_millis(100));
            drop(stream);
        });

        let error = socket_request_with_timeout(
            &path,
            json!({ "command": "status" }),
            Duration::from_millis(20),
        )
        .unwrap_err();
        assert_eq!(error.kind(), io::ErrorKind::TimedOut);
        server.join().unwrap();
        fs::remove_file(path).unwrap();
    }

    #[test]
    fn invalid_status_profile_is_rejected() {
        assert_eq!(Profile::parse("balanced"), Some(Profile::Balanced));
        assert_eq!(Profile::parse("performance"), Some(Profile::Performance));
        assert_eq!(Profile::parse("power-saver"), Some(Profile::PowerSaver));
        assert_eq!(Profile::parse("unknown"), None);
    }
}
