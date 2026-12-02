// SPDX-License-Identifier: MIT
//
// Internal-keyboard-only evdev remapper: JIS 106 keycaps -> US XKB symbols.
// The device discovery, capability mirroring and keycap map follow
// keyboard/jp106-remap.c. Modifier state is tracked per physical key so
// simultaneous remapped keys cannot release each other's injected modifiers.

use std::collections::BTreeMap;
use std::ffi::CString;
use std::fs;
use std::io;
use std::mem::{offset_of, size_of};
use std::os::raw::{c_char, c_int, c_ulong, c_void};
use std::os::unix::ffi::OsStrExt;
use std::os::unix::io::RawFd;
use std::path::{Path, PathBuf};
use std::process::ExitCode;
use std::sync::atomic::{AtomicBool, Ordering};

const NAME: &str = "JP106 Keyboard Map";
const INTERNAL_NAME: &str = "AT Translated Set 2 keyboard";
const READ_BATCH: usize = 32;
const POLL_TIMEOUT_MS: c_int = 1_000;

const EV_SYN: u16 = 0x00;
const EV_KEY: u16 = 0x01;
const EV_ABS: u16 = 0x03;
const EV_MAX: u16 = 0x1f;
const SYN_REPORT: u16 = 0;
const SYN_CONFIG: u16 = 1;
const SYN_MT_REPORT: u16 = 2;
const SYN_DROPPED: u16 = 3;

const KEY_2: u16 = 0x03;
const KEY_6: u16 = 0x07;
const KEY_7: u16 = 0x08;
const KEY_8: u16 = 0x09;
const KEY_9: u16 = 0x0a;
const KEY_0: u16 = 0x0b;
const KEY_MINUS: u16 = 0x0c;
const KEY_EQUAL: u16 = 0x0d;
const KEY_LEFTCTRL: u16 = 0x1d;
const KEY_LEFTBRACE: u16 = 0x1a;
const KEY_RIGHTBRACE: u16 = 0x1b;
const KEY_SEMICOLON: u16 = 0x27;
const KEY_APOSTROPHE: u16 = 0x28;
const KEY_GRAVE: u16 = 0x29;
const KEY_LEFTSHIFT: u16 = 0x2a;
const KEY_BACKSLASH: u16 = 0x2b;
const KEY_RIGHTSHIFT: u16 = 0x36;
const KEY_SPACE: u16 = 0x39;
const KEY_ZENKAKUHANKAKU: u16 = 0x55;
const KEY_RO: u16 = 0x59;
const KEY_KATAKANAHIRAGANA: u16 = 0x5d;
const KEY_HENKAN: u16 = 0x5c;
const KEY_MUHENKAN: u16 = 0x5e;
const KEY_RIGHTCTRL: u16 = 0x61;
const KEY_PAGEUP: u16 = 0x68;
const KEY_PAGEDOWN: u16 = 0x6d;
const KEY_YEN: u16 = 0x7c;
const KEY_VOICECOMMAND: u16 = 0x246;
const KEY_4: u16 = 0x05;
const KEY_MAX: u16 = 0x2ff;
const ABS_MAX: u16 = 0x3f;
const BUS_I8042: u16 = 0x11;

const IOC_NONE: u32 = 0;
const IOC_WRITE: u32 = 1;
const IOC_READ: u32 = 2;
const IOC_DIR_SHIFT: u32 = 30;
// _IOC_SIZEBITS is 14, but the size field starts at bit 16 (after the 8-bit
// type and the 8-bit number). Using 14 here silently produced request numbers
// the kernel did not recognise, so every UI_SET_* ioctl failed with EINVAL.
const IOC_SIZE_SHIFT: u32 = 16;
const IOC_TYPE_SHIFT: u32 = 8;

const fn ioc(direction: u32, type_: u8, number: u8, size: u32) -> c_ulong {
    ((direction << IOC_DIR_SHIFT) | (size << IOC_SIZE_SHIFT) | ((type_ as u32) << IOC_TYPE_SHIFT) | number as u32) as c_ulong
}

const fn ioc_none(type_: u8, number: u8) -> c_ulong {
    ioc(IOC_NONE, type_, number, 0)
}

const fn ioc_int(type_: u8, number: u8) -> c_ulong {
    ioc(IOC_WRITE, type_, number, size_of::<c_int>() as u32)
}

const UI_DEV_CREATE: c_ulong = ioc_none(b'U', 1);
const UI_DEV_DESTROY: c_ulong = ioc_none(b'U', 2);
const UI_DEV_SETUP: c_ulong = ioc(IOC_WRITE, b'U', 3, size_of::<UinputSetup>() as u32);
const UI_ABS_SETUP: c_ulong = ioc(IOC_WRITE, b'U', 4, size_of::<UinputAbsSetup>() as u32);
const UI_SET_EVBIT: c_ulong = ioc_int(b'U', 100);
const UI_SET_KEYBIT: c_ulong = ioc_int(b'U', 101);
const UI_SET_ABSBIT: c_ulong = ioc_int(b'U', 103);
const EVIOCGRAB: c_ulong = ioc_int(b'E', 0x90);

const fn eviocgbit(event_type: u16, length: usize) -> c_ulong {
    ioc(IOC_READ, b'E', (0x20 + event_type) as u8, length as u32)
}

const fn eviocgabs(axis: u16) -> c_ulong {
    ioc(IOC_READ, b'E', (0x40 + axis) as u8, size_of::<InputAbsinfo>() as u32)
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct InputEvent {
    time: libc::timeval,
    type_: u16,
    code: u16,
    value: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct InputId {
    bustype: u16,
    vendor: u16,
    product: u16,
    version: u16,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct InputAbsinfo {
    value: i32,
    minimum: i32,
    maximum: i32,
    fuzz: i32,
    flat: i32,
    resolution: i32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug)]
struct UinputSetup {
    id: InputId,
    name: [u8; 80],
    ff_effects_max: u32,
}

#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
struct UinputAbsSetup {
    code: u16,
    absinfo: InputAbsinfo,
}

// Linux UAPI ABI checks. These fail at compile time if a libc/platform change
// alters the structures or the natural padding expected by the kernel.
const _: () = assert!(size_of::<InputEvent>() == size_of::<libc::timeval>() + 8);
const _: () = assert!(align_of::<InputEvent>() == align_of::<libc::timeval>());
const _: () = assert!(offset_of!(InputEvent, time) == 0);
const _: () = assert!(offset_of!(InputEvent, type_) == size_of::<libc::timeval>());
const _: () = assert!(offset_of!(InputEvent, code) == size_of::<libc::timeval>() + 2);
const _: () = assert!(offset_of!(InputEvent, value) == size_of::<libc::timeval>() + 4);
const _: () = assert!(size_of::<InputId>() == 8);
const _: () = assert!(offset_of!(InputId, vendor) == 2);
const _: () = assert!(offset_of!(InputId, product) == 4);
const _: () = assert!(offset_of!(InputId, version) == 6);
const _: () = assert!(size_of::<InputAbsinfo>() == 24);
const _: () = assert!(offset_of!(InputAbsinfo, minimum) == 4);
const _: () = assert!(offset_of!(InputAbsinfo, resolution) == 20);
const _: () = assert!(size_of::<UinputSetup>() == 92);
const _: () = assert!(offset_of!(UinputSetup, name) == 8);
const _: () = assert!(offset_of!(UinputSetup, ff_effects_max) == 88);
const _: () = assert!(size_of::<UinputAbsSetup>() == 28);
const _: () = assert!(offset_of!(UinputAbsSetup, absinfo) == 4);
const _: () = assert!(size_of::<libc::c_ulong>() == size_of::<usize>());

static SHUTDOWN: AtomicBool = AtomicBool::new(false);

extern "C" fn on_signal(_signal: c_int) {
    SHUTDOWN.store(true, Ordering::Relaxed);
}

fn install_signal_handlers() -> io::Result<()> {
    // SAFETY: all fields are initialized, and the handler only performs a
    // lock-free atomic store.
    unsafe {
        let mut action: libc::sigaction = std::mem::zeroed();
        action.sa_sigaction = on_signal as *const () as libc::sighandler_t;
        if libc::sigemptyset(&mut action.sa_mask) != 0 {
            return Err(io::Error::last_os_error());
        }
        action.sa_flags = 0;
        for signal in [libc::SIGINT, libc::SIGTERM] {
            if libc::sigaction(signal, &action, std::ptr::null_mut()) != 0 {
                return Err(context(format!("sigaction({signal})"), io::Error::last_os_error()));
            }
        }
    }
    Ok(())
}

fn context(operation: impl Into<String>, error: io::Error) -> io::Error {
    io::Error::new(error.kind(), format!("{}: {error}", operation.into()))
}

fn interrupted() -> io::Error {
    io::Error::new(io::ErrorKind::Interrupted, "interrupted by shutdown signal")
}

// musl's libc::ioctl takes a c_int request, glibc's takes c_ulong. The RPM is
// built against glibc while the test container may be musl.
#[cfg(target_env = "musl")]
type IoctlRequest = c_int;
#[cfg(not(target_env = "musl"))]
type IoctlRequest = c_ulong;

fn ioctl<T>(fd: RawFd, request: c_ulong, operation: &str, argument: &mut T) -> io::Result<()> {
    loop {
        // SAFETY: fd is a live descriptor and argument points to a live T for
        // the duration of the ioctl, as required by the Linux ioctl ABI.
        let result = unsafe { libc::ioctl(fd, request as IoctlRequest, argument as *mut T as *mut c_void) };
        if result >= 0 {
            return Ok(());
        }
        let error = io::Error::last_os_error();
        if error.kind() != io::ErrorKind::Interrupted {
            return Err(context(operation, error));
        }
    }
}

fn ioctl_int(fd: RawFd, request: c_ulong, operation: &str, value: c_int) -> io::Result<()> {
    let mut argument = value;
    ioctl(fd, request, operation, &mut argument)
}

struct OwnedFd {
    fd: RawFd,
}

impl OwnedFd {
    fn open(path: &Path, flags: c_int) -> io::Result<Self> {
        let path = CString::new(path.as_os_str().as_bytes())
            .map_err(|_| io::Error::new(io::ErrorKind::InvalidInput, "path contains a NUL byte"))?;
        // SAFETY: path is NUL-terminated and remains alive for the call.
        let fd = unsafe { libc::open(path.as_ptr() as *const c_char, flags | libc::O_CLOEXEC | libc::O_NONBLOCK) };
        if fd < 0 {
            return Err(context(format!("open {}", path.to_string_lossy()), io::Error::last_os_error()));
        }
        Ok(Self { fd })
    }

    fn get(&self) -> RawFd {
        self.fd
    }

    fn close(&mut self) -> io::Result<()> {
        if self.fd < 0 {
            return Ok(());
        }
        let fd = self.fd;
        self.fd = -1;
        // Linux closes the descriptor even when close reports EINTR; retrying
        // could close an unrelated descriptor that reused the number.
        if unsafe { libc::close(fd) } != 0 {
            return Err(io::Error::last_os_error());
        }
        Ok(())
    }
}

impl Drop for OwnedFd {
    fn drop(&mut self) {
        let _ = self.close();
    }
}

struct Keyboard {
    fd: OwnedFd,
    grabbed: bool,
}

impl Keyboard {
    fn open(path: &Path) -> io::Result<Self> {
        Ok(Self { fd: OwnedFd::open(path, libc::O_RDONLY)?, grabbed: false })
    }

    fn fd(&self) -> RawFd {
        self.fd.get()
    }

    fn grab(&mut self) -> io::Result<()> {
        ioctl_int(self.fd(), EVIOCGRAB, "EVIOCGRAB(1)", 1)?;
        self.grabbed = true;
        Ok(())
    }

    fn ungrab(&mut self) -> io::Result<()> {
        if !self.grabbed {
            return Ok(());
        }
        ioctl_int(self.fd(), EVIOCGRAB, "EVIOCGRAB(0)", 0)?;
        self.grabbed = false;
        Ok(())
    }

    fn close(&mut self) -> io::Result<()> {
        self.fd.close()
    }
}

impl Drop for Keyboard {
    fn drop(&mut self) {
        if self.grabbed {
            let _ = self.ungrab();
        }
    }
}

struct Uinput {
    fd: OwnedFd,
    created: bool,
}

impl Uinput {
    fn create(capabilities: &Capabilities) -> io::Result<Self> {
        let mut device = Self { fd: OwnedFd::open(Path::new("/dev/uinput"), libc::O_WRONLY)?, created: false };
        let fd = device.fd.get();

        for event_type in 1..=EV_MAX {
            if capabilities.events.contains(event_type) {
                ioctl_int(fd, UI_SET_EVBIT, &format!("UI_SET_EVBIT({event_type})"), event_type as c_int)?;
            }
        }
        for code in 0..=KEY_MAX {
            if capabilities.keys.contains(code) {
                ioctl_int(fd, UI_SET_KEYBIT, &format!("UI_SET_KEYBIT({code})"), code as c_int)?;
            }
        }
        // The real JIS keyboard does not advertise the voice-command key.
        ioctl_int(fd, UI_SET_KEYBIT, "UI_SET_KEYBIT(KEY_VOICECOMMAND)", KEY_VOICECOMMAND as c_int)?;

        for axis in 0..=ABS_MAX {
            if !capabilities.absolute.contains(axis) {
                continue;
            }
            let absinfo = capabilities.absinfo[axis as usize];
            if absinfo.maximum <= absinfo.minimum {
                continue;
            }
            let mut setup = UinputAbsSetup { code: axis, absinfo };
            ioctl(fd, UI_ABS_SETUP, &format!("UI_ABS_SETUP({axis})"), &mut setup)?;
            ioctl_int(fd, UI_SET_ABSBIT, &format!("UI_SET_ABSBIT({axis})"), axis as c_int)?;
        }

        let mut setup: UinputSetup = unsafe { std::mem::zeroed() };
        setup.id = InputId { bustype: BUS_I8042, vendor: 1, product: 1, version: 0 };
        let name = NAME.as_bytes();
        setup.name[..name.len()].copy_from_slice(name);
        ioctl(fd, UI_DEV_SETUP, "UI_DEV_SETUP", &mut setup)?;
        ioctl_int(fd, UI_DEV_CREATE, "UI_DEV_CREATE", 0)?;
        device.created = true;
        Ok(device)
    }

    fn fd(&self) -> RawFd {
        self.fd.get()
    }

    fn destroy(&mut self) -> io::Result<()> {
        if !self.created {
            return Ok(());
        }
        ioctl_int(self.fd(), UI_DEV_DESTROY, "UI_DEV_DESTROY", 0)?;
        self.created = false;
        Ok(())
    }

    fn close(&mut self) -> io::Result<()> {
        self.fd.close()
    }
}

impl Drop for Uinput {
    fn drop(&mut self) {
        if self.created {
            let _ = self.destroy();
        }
    }
}

const BITS_PER_LONG: usize = size_of::<libc::c_ulong>() * 8;

const fn bitmap_words(max: usize) -> usize {
    (max.saturating_sub(1) / BITS_PER_LONG) + 1
}

#[repr(transparent)]
struct Bitmap<const WORDS: usize>([libc::c_ulong; WORDS]);

impl<const WORDS: usize> Bitmap<WORDS> {
    fn contains(&self, code: u16) -> bool {
        let code = code as usize;
        self.0[code / BITS_PER_LONG] & (1 << (code % BITS_PER_LONG)) != 0
    }
}

struct Capabilities {
    events: Bitmap<{ bitmap_words(EV_MAX as usize) }>,
    keys: Bitmap<{ bitmap_words(KEY_MAX as usize) }>,
    absolute: Bitmap<{ bitmap_words(ABS_MAX as usize) }>,
    absinfo: [InputAbsinfo; ABS_MAX as usize + 1],
}

fn read_capabilities(fd: RawFd) -> io::Result<Capabilities> {
    let mut capabilities = Capabilities {
        events: Bitmap([0; bitmap_words(EV_MAX as usize)]),
        keys: Bitmap([0; bitmap_words(KEY_MAX as usize)]),
        absolute: Bitmap([0; bitmap_words(ABS_MAX as usize)]),
        absinfo: [InputAbsinfo::default(); ABS_MAX as usize + 1],
    };
    ioctl(
        fd,
        eviocgbit(0, size_of_val(&capabilities.events.0)),
        "EVIOCGBIT(EV_SYN)",
        &mut capabilities.events.0,
    )?;
    ioctl(
        fd,
        eviocgbit(EV_KEY, size_of_val(&capabilities.keys.0)),
        "EVIOCGBIT(EV_KEY)",
        &mut capabilities.keys.0,
    )?;
    ioctl(
        fd,
        eviocgbit(EV_ABS, size_of_val(&capabilities.absolute.0)),
        "EVIOCGBIT(EV_ABS)",
        &mut capabilities.absolute.0,
    )?;
    for axis in 0..=ABS_MAX {
        if !capabilities.absolute.contains(axis) {
            continue;
        }
        let mut absinfo = InputAbsinfo::default();
        ioctl(fd, eviocgabs(axis), &format!("EVIOCGABS({axis})"), &mut absinfo)?;
        if absinfo.maximum > absinfo.minimum {
            capabilities.absinfo[axis as usize] = absinfo;
        }
    }
    Ok(capabilities)
}

fn read_optional_text(path: &Path) -> io::Result<Option<String>> {
    match fs::read_to_string(path) {
        Ok(text) => Ok(Some(text)),
        Err(error) if error.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(error) => Err(context(format!("read {}", path.display()), error)),
    }
}

fn find_internal_keyboard() -> io::Result<Option<PathBuf>> {
    let entries = fs::read_dir("/sys/class/input")
        .map_err(|error| context("read /sys/class/input", error))?;
    for entry in entries {
        let entry = entry.map_err(|error| context("read /sys/class/input entry", error))?;
        let file_name = entry.file_name();
        let Some(event_name) = file_name.to_str() else { continue };
        let Some(suffix) = event_name.strip_prefix("event") else { continue };
        if suffix.is_empty() || !suffix.bytes().all(|byte| byte.is_ascii_digit()) {
            continue;
        }

        let name_path = Path::new("/sys/class/input").join(event_name).join("device/name");
        let Some(name) = read_optional_text(&name_path)? else { continue };
        if name.trim_end_matches(['\r', '\n']) != INTERNAL_NAME {
            continue;
        }
        let device_path = Path::new("/sys/class/input").join(event_name).join("device");
        let resolved = fs::canonicalize(&device_path)
            .map_err(|error| context(format!("canonicalize {}", device_path.display()), error))?;
        if resolved.to_string_lossy().contains("/devices/virtual/") {
            continue;
        }
        return Ok(Some(Path::new("/dev/input").join(event_name)));
    }
    Ok(None)
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum ShiftNeed {
    Neutral,
    Required,
    Suppress,
}

#[derive(Clone, Copy, Debug)]
struct Mapping {
    output: u16,
    shift: ShiftNeed,
    ctrl: bool,
}

impl Mapping {
    fn plain(output: u16) -> Self {
        Self { output, shift: ShiftNeed::Neutral, ctrl: false }
    }

    fn shifted(output: u16) -> Self {
        Self { output, shift: ShiftNeed::Required, ctrl: false }
    }

    fn suppressed(output: u16) -> Self {
        Self { output, shift: ShiftNeed::Suppress, ctrl: false }
    }

    fn ctrl(output: u16) -> Self {
        Self { output, shift: ShiftNeed::Neutral, ctrl: true }
    }
}

fn remap(code: u16, shift: bool) -> Option<Mapping> {
    let mapping = match code {
        // This machine reports the physical Zenkaku/Hankaku key as KEY_GRAVE.
        KEY_GRAVE | KEY_ZENKAKUHANKAKU => Mapping::ctrl(KEY_SPACE),
        KEY_2 if shift => Mapping::shifted(KEY_APOSTROPHE),
        KEY_2 => Mapping::plain(KEY_2),
        KEY_6 if shift => Mapping::shifted(KEY_7),
        KEY_6 => Mapping::plain(KEY_6),
        KEY_7 if shift => Mapping::suppressed(KEY_APOSTROPHE), // '
        KEY_7 => Mapping::plain(KEY_7),
        KEY_8 if shift => Mapping::shifted(KEY_9),
        KEY_8 => Mapping::plain(KEY_8),
        KEY_9 if shift => Mapping::shifted(KEY_0),
        KEY_9 => Mapping::plain(KEY_9),
        KEY_0 if shift => Mapping::suppressed(KEY_0),
        KEY_0 => Mapping::plain(KEY_0),
        KEY_MINUS if shift => Mapping::suppressed(KEY_EQUAL), // =
        KEY_MINUS => Mapping::plain(KEY_MINUS),                // -
        KEY_EQUAL if shift => Mapping::shifted(KEY_GRAVE),
        KEY_EQUAL => Mapping::shifted(KEY_6), // ^
        // CHECKLIST: unshifted yen is $, shifted yen is |. The C source's
        // unconditional KEY_4 mapping was the old behavior being replaced.
        KEY_YEN if shift => Mapping::shifted(KEY_BACKSLASH), // |
        KEY_YEN => Mapping::shifted(KEY_4),                  // $
        KEY_MUHENKAN => Mapping::plain(KEY_PAGEUP),
        KEY_HENKAN => Mapping::plain(KEY_PAGEDOWN),
        KEY_KATAKANAHIRAGANA => Mapping::plain(KEY_VOICECOMMAND),
        KEY_RO if shift => Mapping::shifted(KEY_MINUS), // _
        KEY_RO => Mapping::plain(KEY_BACKSLASH),        // \
        KEY_LEFTBRACE if shift => Mapping::suppressed(KEY_GRAVE), // `
        KEY_LEFTBRACE => Mapping::shifted(KEY_2), // @
        KEY_RIGHTBRACE => Mapping::plain(KEY_LEFTBRACE), // [ {
        KEY_SEMICOLON if shift => Mapping::shifted(KEY_EQUAL), // +
        KEY_SEMICOLON => Mapping::plain(KEY_SEMICOLON), // ;
        KEY_APOSTROPHE if shift => Mapping::shifted(KEY_8),
        KEY_APOSTROPHE => Mapping::shifted(KEY_SEMICOLON), // : *
        KEY_BACKSLASH => Mapping::plain(KEY_RIGHTBRACE), // ] }
        _ => return None,
    };
    Some(mapping)
}

#[derive(Clone, Copy, Debug)]
struct KeyState {
    output: u16,
    shift: ShiftNeed,
    ctrl: bool,
}

#[derive(Default)]
struct Remapper {
    keys: BTreeMap<u16, KeyState>,
    pressed_outputs: BTreeMap<u16, usize>,
    left_shift: bool,
    right_shift: bool,
    left_ctrl: bool,
    right_ctrl: bool,
    output_left_shift: bool,
    output_right_shift: bool,
    output_left_ctrl: bool,
    output_right_ctrl: bool,
    synthetic_shift: bool,
    synthetic_ctrl: bool,
    shift_required: usize,
    shift_suppressed: usize,
    ctrl_required: usize,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum FrameAction {
    Continue,
    Report,
    Dropped,
}

impl InputEvent {
    fn key(code: u16, value: i32) -> Self {
        Self { type_: EV_KEY, code, value, ..Self::default() }
    }

    fn with_code(mut self, code: u16) -> Self {
        self.code = code;
        self
    }
}

impl Remapper {
    fn physical_shift(&self) -> bool {
        self.left_shift || self.right_shift
    }

    fn physical_ctrl(&self) -> bool {
        self.left_ctrl || self.right_ctrl
    }

    fn mapping(&self, code: u16) -> Mapping {
        remap(code, self.physical_shift()).unwrap_or(Mapping::plain(code))
    }

    fn key_state(mapping: Mapping) -> KeyState {
        KeyState { output: mapping.output, shift: mapping.shift, ctrl: mapping.ctrl }
    }

    fn add_demands(&mut self, state: KeyState) {
        match state.shift {
            ShiftNeed::Required => self.shift_required += 1,
            ShiftNeed::Suppress => self.shift_suppressed += 1,
            ShiftNeed::Neutral => {}
        }
        if state.ctrl {
            self.ctrl_required += 1;
        }
    }

    fn remove_demands(&mut self, state: KeyState) {
        match state.shift {
            ShiftNeed::Required => self.shift_required = self.shift_required.saturating_sub(1),
            ShiftNeed::Suppress => self.shift_suppressed = self.shift_suppressed.saturating_sub(1),
            ShiftNeed::Neutral => {}
        }
        if state.ctrl {
            self.ctrl_required = self.ctrl_required.saturating_sub(1);
        }
    }

    fn register_output(&mut self, output: u16) -> bool {
        let count = self.pressed_outputs.entry(output).or_default();
        let first = *count == 0;
        *count += 1;
        first
    }

    fn unregister_output(&mut self, output: u16) -> bool {
        let Some(count) = self.pressed_outputs.get_mut(&output) else { return true };
        if *count <= 1 {
            self.pressed_outputs.remove(&output);
            true
        } else {
            *count -= 1;
            false
        }
    }

    fn set_output_left_shift(&mut self, down: bool, frame: &mut Vec<InputEvent>) {
        if self.output_left_shift != down {
            frame.push(InputEvent::key(KEY_LEFTSHIFT, i32::from(down)));
            self.output_left_shift = down;
        }
    }

    fn set_output_right_shift(&mut self, down: bool, frame: &mut Vec<InputEvent>) {
        if self.output_right_shift != down {
            frame.push(InputEvent::key(KEY_RIGHTSHIFT, i32::from(down)));
            self.output_right_shift = down;
        }
    }

    fn set_output_left_ctrl(&mut self, down: bool, frame: &mut Vec<InputEvent>) {
        if self.output_left_ctrl != down {
            frame.push(InputEvent::key(KEY_LEFTCTRL, i32::from(down)));
            self.output_left_ctrl = down;
        }
    }

    fn set_output_right_ctrl(&mut self, down: bool, frame: &mut Vec<InputEvent>) {
        if self.output_right_ctrl != down {
            frame.push(InputEvent::key(KEY_RIGHTCTRL, i32::from(down)));
            self.output_right_ctrl = down;
        }
    }

    fn suppress_all_shifts(&mut self, frame: &mut Vec<InputEvent>) {
        self.synthetic_shift = false;
        self.set_output_left_shift(false, frame);
        self.set_output_right_shift(false, frame);
    }

    fn ensure_shift(&mut self, frame: &mut Vec<InputEvent>) {
        if self.shift_required > 0 && !self.left_shift && !self.right_shift {
            self.synthetic_shift = true;
            self.set_output_left_shift(true, frame);
            return;
        }

        if self.synthetic_shift {
            // A physical left Shift may have taken ownership of the same
            // output key while the synthetic one was down.
            if self.left_shift {
                self.synthetic_shift = false;
            } else {
                self.synthetic_shift = false;
                self.set_output_left_shift(false, frame);
            }
        }
        self.set_output_left_shift(self.left_shift, frame);
        self.set_output_right_shift(self.right_shift, frame);
    }

    fn ensure_ctrl(&mut self, frame: &mut Vec<InputEvent>) {
        if self.ctrl_required > 0 && !self.left_ctrl && !self.right_ctrl {
            self.synthetic_ctrl = true;
            self.set_output_left_ctrl(true, frame);
            return;
        }

        if self.synthetic_ctrl {
            if self.left_ctrl {
                self.synthetic_ctrl = false;
            } else {
                self.synthetic_ctrl = false;
                self.set_output_left_ctrl(false, frame);
            }
        }
        self.set_output_left_ctrl(self.left_ctrl, frame);
        self.set_output_right_ctrl(self.right_ctrl, frame);
    }

    fn ensure_for_key(&mut self, state: KeyState, frame: &mut Vec<InputEvent>) {
        match state.shift {
            ShiftNeed::Required => self.ensure_shift(frame),
            ShiftNeed::Suppress => self.suppress_all_shifts(frame),
            ShiftNeed::Neutral => {}
        }
        if state.ctrl {
            self.ensure_ctrl(frame);
        }
    }

    fn reconcile_after_release(&mut self, frame: &mut Vec<InputEvent>) {
        if self.shift_suppressed > 0 {
            self.suppress_all_shifts(frame);
        } else {
            self.ensure_shift(frame);
        }
        self.ensure_ctrl(frame);
    }

    fn process_shift(&mut self, event: InputEvent, left: bool, frame: &mut Vec<InputEvent>) {
        if left {
            self.left_shift = event.value > 0;
        } else {
            self.right_shift = event.value > 0;
        }

        if event.value > 0 {
            if self.shift_suppressed > 0 {
                // A suppressed chord owns the shift output; the physical key
                // is still tracked so later mappings see the real state.
                return;
            }
            if left && self.synthetic_shift {
                self.synthetic_shift = false;
            }
            // The physical event itself is the output event; only update our
            // shadow state instead of emitting a duplicate synthetic down.
            if left {
                self.output_left_shift = true;
            } else {
                self.output_right_shift = true;
            }
            frame.push(event);
        } else {
            let output_down = if left { self.output_left_shift } else { self.output_right_shift };
            if left {
                self.output_left_shift = false;
            } else {
                self.output_right_shift = false;
            }
            // If a suppressed chord already released this output, swallowing
            // the physical release avoids a duplicate key-up event.
            if output_down {
                frame.push(event);
            }
            if self.shift_suppressed > 0 {
                self.suppress_all_shifts(frame);
            } else {
                self.ensure_shift(frame);
            }
        }
    }

    fn process_ctrl(&mut self, event: InputEvent, left: bool, frame: &mut Vec<InputEvent>) {
        if left {
            self.left_ctrl = event.value > 0;
        } else {
            self.right_ctrl = event.value > 0;
        }

        if event.value > 0 {
            if left && self.synthetic_ctrl {
                self.synthetic_ctrl = false;
            }
            if left {
                self.output_left_ctrl = true;
            } else {
                self.output_right_ctrl = true;
            }
            frame.push(event);
        } else {
            let output_down = if left { self.output_left_ctrl } else { self.output_right_ctrl };
            if left {
                self.output_left_ctrl = false;
            } else {
                self.output_right_ctrl = false;
            }
            if output_down {
                frame.push(event);
            }
            self.ensure_ctrl(frame);
        }
    }

    fn press(&mut self, event: InputEvent, frame: &mut Vec<InputEvent>) {
        if let Some(state) = self.keys.get(&event.code).copied() {
            self.ensure_for_key(state, frame);
            frame.push(event.with_code(state.output));
            return;
        }

        let state = Self::key_state(self.mapping(event.code));
        self.keys.insert(event.code, state);
        self.add_demands(state);
        let first_output = self.register_output(state.output);
        self.ensure_for_key(state, frame);
        if first_output {
            frame.push(event.with_code(state.output));
        }
    }

    fn repeat(&mut self, event: InputEvent, frame: &mut Vec<InputEvent>) {
        let state = match self.keys.get(&event.code).copied() {
            Some(state) => state,
            None => {
                let state = Self::key_state(self.mapping(event.code));
                self.keys.insert(event.code, state);
                self.add_demands(state);
                self.register_output(state.output);
                state
            }
        };
        self.ensure_for_key(state, frame);
        frame.push(event.with_code(state.output));
    }

    fn release(&mut self, event: InputEvent, frame: &mut Vec<InputEvent>) {
        let Some(state) = self.keys.remove(&event.code) else {
            frame.push(event.with_code(self.mapping(event.code).output));
            return;
        };
        self.remove_demands(state);
        if self.unregister_output(state.output) {
            frame.push(event.with_code(state.output));
        }
        self.reconcile_after_release(frame);
    }

    fn release_all(&mut self, frame: &mut Vec<InputEvent>) {
        let outputs: Vec<u16> = self.pressed_outputs.keys().copied().collect();
        for output in outputs {
            frame.push(InputEvent::key(output, 0));
        }
        self.set_output_left_shift(false, frame);
        self.set_output_right_shift(false, frame);
        self.set_output_left_ctrl(false, frame);
        self.set_output_right_ctrl(false, frame);

        self.keys.clear();
        self.pressed_outputs.clear();
        self.left_shift = false;
        self.right_shift = false;
        self.left_ctrl = false;
        self.right_ctrl = false;
        self.synthetic_shift = false;
        self.synthetic_ctrl = false;
        self.shift_required = 0;
        self.shift_suppressed = 0;
        self.ctrl_required = 0;
    }

    fn process(&mut self, event: InputEvent, frame: &mut Vec<InputEvent>) -> FrameAction {
        if event.type_ == EV_SYN {
            return match event.code {
                SYN_REPORT => FrameAction::Report,
                SYN_DROPPED => {
                    // Do not submit a stale partial frame after the kernel
                    // reports lost events. Release everything we may have
                    // made sticky, then let the caller write one fresh SYN.
                    frame.clear();
                    self.release_all(frame);
                    FrameAction::Dropped
                }
                _ => {
                    frame.push(event);
                    FrameAction::Continue
                }
            };
        }

        if event.type_ != EV_KEY {
            frame.push(event);
            return FrameAction::Continue;
        }

        match event.code {
            KEY_LEFTSHIFT => self.process_shift(event, true, frame),
            KEY_RIGHTSHIFT => self.process_shift(event, false, frame),
            KEY_LEFTCTRL => self.process_ctrl(event, true, frame),
            KEY_RIGHTCTRL => self.process_ctrl(event, false, frame),
            _ => match event.value {
                1 => self.press(event, frame),
                2 => self.repeat(event, frame),
                0 => self.release(event, frame),
                _ => frame.push(event.with_code(self.mapping(event.code).output)),
            },
        }
        FrameAction::Continue
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum WaitResult {
    Ready,
    Timeout,
}

fn wait_fd(fd: RawFd, events: i16, stop_on_signal: bool) -> io::Result<WaitResult> {
    loop {
        if stop_on_signal && SHUTDOWN.load(Ordering::Relaxed) {
            return Err(interrupted());
        }
        let mut pollfd = libc::pollfd { fd, events, revents: 0 };
        // SAFETY: pollfd is valid for one descriptor and the timeout bounds
        // the wait even if a signal is delivered unexpectedly.
        let result = unsafe { libc::poll(&mut pollfd, 1, POLL_TIMEOUT_MS) };
        if result < 0 {
            let error = io::Error::last_os_error();
            if error.kind() == io::ErrorKind::Interrupted {
                if stop_on_signal && SHUTDOWN.load(Ordering::Relaxed) {
                    return Err(interrupted());
                }
                continue;
            }
            return Err(context(format!("poll fd {fd}"), error));
        }
        if result == 0 {
            return Ok(WaitResult::Timeout);
        }
        if pollfd.revents & (libc::POLLNVAL | libc::POLLERR | libc::POLLHUP) != 0 {
            return Err(io::Error::other(format!("poll fd {fd}: revents={:#x}", pollfd.revents)));
        }
        if pollfd.revents & events != 0 {
            return Ok(WaitResult::Ready);
        }
    }
}

fn write_all(fd: RawFd, mut bytes: &[u8], stop_on_signal: bool) -> io::Result<()> {
    while !bytes.is_empty() {
        if stop_on_signal && SHUTDOWN.load(Ordering::Relaxed) {
            return Err(interrupted());
        }
        // SAFETY: bytes points to a live slice and len does not exceed it.
        let result = unsafe { libc::write(fd, bytes.as_ptr().cast(), bytes.len()) };
        if result > 0 {
            bytes = &bytes[result as usize..];
            continue;
        }
        if result == 0 {
            return Err(io::Error::new(io::ErrorKind::WriteZero, "write returned zero"));
        }
        let error = io::Error::last_os_error();
        match error.kind() {
            io::ErrorKind::Interrupted => continue,
            io::ErrorKind::WouldBlock => {
                wait_fd(fd, libc::POLLOUT, stop_on_signal)?;
            }
            _ => return Err(error),
        }
    }
    Ok(())
}

fn flush_frame(fd: RawFd, frame: &mut Vec<InputEvent>, stop_on_signal: bool) -> io::Result<()> {
    if frame.is_empty() {
        return Ok(());
    }
    frame.push(InputEvent { type_: EV_SYN, code: SYN_REPORT, ..InputEvent::default() });
    // SAFETY: InputEvent has the asserted Linux input_event layout.
    let bytes = unsafe { std::slice::from_raw_parts(frame.as_ptr().cast::<u8>(), size_of_val(frame.as_slice())) };
    let result = write_all(fd, bytes, stop_on_signal);
    if result.is_ok() {
        frame.clear();
    }
    result
}

fn read_batch(fd: RawFd, path: &Path, events: &mut [InputEvent; READ_BATCH]) -> io::Result<Option<usize>> {
    loop {
        // SAFETY: events is a live array and the byte length is its exact size.
        let result = unsafe { libc::read(fd, events.as_mut_ptr().cast(), size_of_val(events)) };
        if result > 0 {
            let bytes = result as usize;
            if bytes % size_of::<InputEvent>() != 0 {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidData,
                    format!("read {}: {bytes} bytes is not a whole input_event", path.display()),
                ));
            }
            return Ok(Some(bytes / size_of::<InputEvent>()));
        }
        if result == 0 {
            return Err(io::Error::new(io::ErrorKind::UnexpectedEof, format!("read {}: device closed", path.display())));
        }
        let error = io::Error::last_os_error();
        match error.kind() {
            io::ErrorKind::Interrupted if !SHUTDOWN.load(Ordering::Relaxed) => continue,
            io::ErrorKind::Interrupted => return Ok(None),
            io::ErrorKind::WouldBlock => return Ok(None),
            _ => return Err(context(format!("read {}", path.display()), error)),
        }
    }
}

fn event_loop(keyboard: &Keyboard, uinput: &Uinput, remapper: &mut Remapper, path: &Path) -> io::Result<()> {
    let mut frame = Vec::with_capacity(128);
    let mut events = [InputEvent::default(); READ_BATCH];
    loop {
        if SHUTDOWN.load(Ordering::Relaxed) {
            return Ok(());
        }
        match wait_fd(keyboard.fd(), libc::POLLIN, true) {
            Ok(WaitResult::Ready) => {}
            Ok(WaitResult::Timeout) => continue,
            Err(error) if error.kind() == io::ErrorKind::Interrupted => return Ok(()),
            Err(error) => return Err(error),
        }

        let Some(count) = read_batch(keyboard.fd(), path, &mut events)? else { continue };
        for event in &events[..count] {
            match remapper.process(*event, &mut frame) {
                FrameAction::Continue => {}
                FrameAction::Report | FrameAction::Dropped => {
                    flush_frame(uinput.fd(), &mut frame, true)
                        .map_err(|error| context("write /dev/uinput", error))?;
                }
            }
        }
    }
}

fn record_cleanup(result: io::Result<()>, operation: &str, first_error: &mut Option<io::Error>) {
    if let Err(error) = result {
        eprintln!("jp106-remap: {operation}: {error}");
        if first_error.is_none() {
            *first_error = Some(error);
        }
    }
}

fn shutdown(keyboard: &mut Keyboard, uinput: &mut Uinput, remapper: &mut Remapper) -> io::Result<()> {
    let mut first_error = None;
    let mut frame = Vec::with_capacity(128);
    remapper.release_all(&mut frame);
    record_cleanup(
        flush_frame(uinput.fd(), &mut frame, false).map_err(|error| context("cleanup write /dev/uinput", error)),
        "release injected keys",
        &mut first_error,
    );
    record_cleanup(keyboard.ungrab(), "release keyboard grab", &mut first_error);
    record_cleanup(uinput.destroy(), "destroy uinput device", &mut first_error);
    record_cleanup(uinput.close(), "close uinput fd", &mut first_error);
    record_cleanup(keyboard.close(), "close keyboard fd", &mut first_error);
    match first_error {
        Some(error) => Err(error),
        None => Ok(()),
    }
}

fn run() -> io::Result<()> {
    install_signal_handlers()?;
    let path = find_internal_keyboard()?
        .ok_or_else(|| io::Error::new(io::ErrorKind::NotFound, "internal keyboard not found"))?;
    let mut keyboard = Keyboard::open(&path)?;
    let capabilities = read_capabilities(keyboard.fd())?;
    let mut uinput = Uinput::create(&capabilities)?;
    keyboard.grab()?;

    let mut remapper = Remapper::default();
    let loop_result = event_loop(&keyboard, &uinput, &mut remapper, &path);
    let cleanup_result = shutdown(&mut keyboard, &mut uinput, &mut remapper);
    loop_result.and(cleanup_result)
}

fn main() -> ExitCode {
    match run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("jp106-remap: {error}");
            ExitCode::FAILURE
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn key(code: u16, value: i32) -> InputEvent {
        InputEvent::key(code, value)
    }

    fn apply(remapper: &mut Remapper, events: &[InputEvent]) -> Vec<InputEvent> {
        let mut frame = Vec::new();
        for event in events {
            remapper.process(*event, &mut frame);
        }
        frame
    }

    fn keys(events: &[InputEvent]) -> Vec<(u16, i32)> {
        events.iter().filter(|event| event.type_ == EV_KEY).map(|event| (event.code, event.value)).collect()
    }

    #[test]
    fn complete_jis_mapping_matches_keycaps() {
        let cases = [
            (KEY_GRAVE, false, Mapping::ctrl(KEY_SPACE)),
            (KEY_ZENKAKUHANKAKU, false, Mapping::ctrl(KEY_SPACE)),
            (KEY_2, false, Mapping::plain(KEY_2)),
            (KEY_2, true, Mapping::shifted(KEY_APOSTROPHE)),
            (KEY_6, false, Mapping::plain(KEY_6)),
            (KEY_6, true, Mapping::shifted(KEY_7)),
            (KEY_7, false, Mapping::plain(KEY_7)),
            (KEY_7, true, Mapping::suppressed(KEY_APOSTROPHE)),
            (KEY_8, false, Mapping::plain(KEY_8)),
            (KEY_8, true, Mapping::shifted(KEY_9)),
            (KEY_9, false, Mapping::plain(KEY_9)),
            (KEY_9, true, Mapping::shifted(KEY_0)),
            (KEY_0, false, Mapping::plain(KEY_0)),
            (KEY_0, true, Mapping::suppressed(KEY_0)),
            (KEY_MINUS, false, Mapping::plain(KEY_MINUS)),
            (KEY_MINUS, true, Mapping::suppressed(KEY_EQUAL)),
            (KEY_EQUAL, false, Mapping::shifted(KEY_6)),
            (KEY_EQUAL, true, Mapping::shifted(KEY_GRAVE)),
            (KEY_YEN, false, Mapping::shifted(KEY_4)),
            (KEY_YEN, true, Mapping::shifted(KEY_BACKSLASH)),
            (KEY_MUHENKAN, false, Mapping::plain(KEY_PAGEUP)),
            (KEY_HENKAN, false, Mapping::plain(KEY_PAGEDOWN)),
            (KEY_KATAKANAHIRAGANA, false, Mapping::plain(KEY_VOICECOMMAND)),
            (KEY_RO, false, Mapping::plain(KEY_BACKSLASH)),
            (KEY_RO, true, Mapping::shifted(KEY_MINUS)),
            (KEY_LEFTBRACE, false, Mapping::shifted(KEY_2)),
            (KEY_LEFTBRACE, true, Mapping::suppressed(KEY_GRAVE)),
            (KEY_RIGHTBRACE, false, Mapping::plain(KEY_LEFTBRACE)),
            (KEY_RIGHTBRACE, true, Mapping::plain(KEY_LEFTBRACE)),
            (KEY_SEMICOLON, false, Mapping::plain(KEY_SEMICOLON)),
            (KEY_SEMICOLON, true, Mapping::shifted(KEY_EQUAL)),
            (KEY_APOSTROPHE, false, Mapping::shifted(KEY_SEMICOLON)),
            (KEY_APOSTROPHE, true, Mapping::shifted(KEY_8)),
            (KEY_BACKSLASH, false, Mapping::plain(KEY_RIGHTBRACE)),
            (KEY_BACKSLASH, true, Mapping::plain(KEY_RIGHTBRACE)),
        ];
        for (code, shift, expected) in cases {
            let actual = remap(code, shift).unwrap_or_else(|| panic!("missing mapping for {code:#x}, shift={shift}"));
            assert_eq!(actual.output, expected.output, "code={code:#x}, shift={shift}");
            assert_eq!(actual.shift, expected.shift, "code={code:#x}, shift={shift}");
            assert_eq!(actual.ctrl, expected.ctrl, "code={code:#x}, shift={shift}");
        }
        assert!(remap(KEY_SPACE, false).is_none());
    }

    #[test]
    fn yen_emits_dollar_or_pipe_with_correct_shift() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[key(KEY_YEN, 1), key(KEY_YEN, 2), key(KEY_YEN, 0)])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_4, 1),
            (KEY_4, 2),
            (KEY_4, 0),
            (KEY_LEFTSHIFT, 0),
        ]);

        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[key(KEY_LEFTSHIFT, 1), key(KEY_YEN, 1), key(KEY_YEN, 0), key(KEY_LEFTSHIFT, 0)])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_BACKSLASH, 1),
            (KEY_BACKSLASH, 0),
            (KEY_LEFTSHIFT, 0),
        ]);
    }

    #[test]
    fn press_repeat_and_release_are_distinct() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[key(KEY_LEFTBRACE, 1), key(KEY_LEFTBRACE, 2), key(KEY_LEFTBRACE, 0)])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_2, 1),
            (KEY_2, 2),
            (KEY_2, 0),
            (KEY_LEFTSHIFT, 0),
        ]);

        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[key(KEY_LEFTBRACE, 0)])), vec![(KEY_2, 0)]);
    }

    #[test]
    fn concurrent_shift_chords_share_injection_until_last_release() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTBRACE, 1),
            key(KEY_EQUAL, 1),
            key(KEY_LEFTBRACE, 0),
            key(KEY_EQUAL, 2),
            key(KEY_EQUAL, 0),
        ])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_2, 1),
            (KEY_6, 1),
            (KEY_2, 0),
            (KEY_6, 2),
            (KEY_6, 0),
            (KEY_LEFTSHIFT, 0),
        ]);
    }

    #[test]
    fn concurrent_ctrl_chords_share_injection_until_last_release() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_GRAVE, 1),
            key(KEY_ZENKAKUHANKAKU, 1),
            key(KEY_GRAVE, 0),
            key(KEY_ZENKAKUHANKAKU, 0),
        ])), vec![
            (KEY_LEFTCTRL, 1),
            (KEY_SPACE, 1),
            (KEY_SPACE, 0),
            (KEY_LEFTCTRL, 0),
        ]);
    }

    #[test]
    fn left_and_right_modifiers_have_independent_state() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTSHIFT, 1),
            key(KEY_RIGHTSHIFT, 1),
            key(KEY_LEFTSHIFT, 0),
            key(KEY_2, 1),
            key(KEY_2, 0),
            key(KEY_RIGHTSHIFT, 0),
        ])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_RIGHTSHIFT, 1),
            (KEY_LEFTSHIFT, 0),
            (KEY_APOSTROPHE, 1),
            (KEY_APOSTROPHE, 0),
            (KEY_RIGHTSHIFT, 0),
        ]);

        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTCTRL, 1),
            key(KEY_RIGHTCTRL, 1),
            key(KEY_LEFTCTRL, 0),
            key(KEY_GRAVE, 1),
            key(KEY_GRAVE, 0),
            key(KEY_RIGHTCTRL, 0),
        ])), vec![
            (KEY_LEFTCTRL, 1),
            (KEY_RIGHTCTRL, 1),
            (KEY_LEFTCTRL, 0),
            (KEY_SPACE, 1),
            (KEY_SPACE, 0),
            (KEY_RIGHTCTRL, 0),
        ]);
    }

    #[test]
    fn shared_suppression_restores_shift_only_after_last_key() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTSHIFT, 1),
            key(KEY_7, 1),
            key(KEY_0, 1),
            key(KEY_7, 0),
            key(KEY_0, 0),
            key(KEY_LEFTSHIFT, 0),
        ])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_LEFTSHIFT, 0),
            (KEY_APOSTROPHE, 1),
            (KEY_0, 1),
            (KEY_APOSTROPHE, 0),
            (KEY_0, 0),
            (KEY_LEFTSHIFT, 1),
            (KEY_LEFTSHIFT, 0),
        ]);
    }

    #[test]
    fn shift_released_before_suppressed_key_does_not_stick() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTSHIFT, 1),
            key(KEY_7, 1),
            key(KEY_LEFTSHIFT, 0),
            key(KEY_7, 0),
        ])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_LEFTSHIFT, 0),
            (KEY_APOSTROPHE, 1),
            (KEY_APOSTROPHE, 0),
        ]);
    }

    #[test]
    fn same_output_code_is_not_released_by_an_earlier_source() {
        let mut remapper = Remapper::default();
        assert_eq!(keys(&apply(&mut remapper, &[
            key(KEY_LEFTSHIFT, 1),
            key(KEY_2, 1),
            key(KEY_7, 1),
            key(KEY_2, 0),
            key(KEY_7, 0),
            key(KEY_LEFTSHIFT, 0),
        ])), vec![
            (KEY_LEFTSHIFT, 1),
            (KEY_APOSTROPHE, 1),
            (KEY_LEFTSHIFT, 0),
            (KEY_APOSTROPHE, 0),
            (KEY_LEFTSHIFT, 1),
            (KEY_LEFTSHIFT, 0),
        ]);
    }

    #[test]
    fn syn_dropped_releases_all_keys_known_to_be_down() {
        let mut remapper = Remapper::default();
        let mut frame = Vec::new();
        remapper.process(key(KEY_LEFTBRACE, 1), &mut frame);
        remapper.process(key(KEY_GRAVE, 1), &mut frame);
        frame.clear();
        assert_eq!(remapper.process(InputEvent { type_: EV_SYN, code: SYN_DROPPED, ..InputEvent::default() }, &mut frame), FrameAction::Dropped);
        assert_eq!(keys(&frame), vec![
            (KEY_2, 0),
            (KEY_SPACE, 0),
            (KEY_LEFTSHIFT, 0),
            (KEY_LEFTCTRL, 0),
        ]);
        assert!(remapper.keys.is_empty());
        assert!(remapper.pressed_outputs.is_empty());
        assert!(!remapper.synthetic_shift);
        assert!(!remapper.synthetic_ctrl);
    }

    #[test]
    fn ioctl_request_numbers_match_linux_uapi() {
        // Values from include/uapi/linux/uinput.h and linux/input.h. A wrong
        // _IOC_SIZESHIFT makes the kernel reject every request with EINVAL.
        assert_eq!(UI_SET_EVBIT, 0x4004_5564);
        assert_eq!(UI_SET_KEYBIT, 0x4004_5565);
        assert_eq!(UI_SET_ABSBIT, 0x4004_5567);
        assert_eq!(UI_DEV_CREATE, 0x0000_5501);
        assert_eq!(UI_DEV_DESTROY, 0x0000_5502);
        assert_eq!(UI_DEV_SETUP, 0x405c_5503);
        assert_eq!(UI_ABS_SETUP, 0x401c_5504);
        assert_eq!(EVIOCGRAB, 0x4004_4590);
        assert_eq!(eviocgabs(0), 0x8018_4540);
    }
}
