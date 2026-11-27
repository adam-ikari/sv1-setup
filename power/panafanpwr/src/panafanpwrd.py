#!/usr/bin/env python3
# Copyright (C) 2026 szern <szern@aporianet.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""panafanpwrd - Panasonic CF-series power profile daemon.

Mirrors power-profiles-daemon profile changes (via
org.freedesktop.UPower.PowerProfiles D-Bus interface) to EC ACPI methods,
and exposes a Unix socket for user-space CLI control without sudo.

Config: /etc/panafanpwrd.conf
"""

import argparse
import asyncio
import configparser
import importlib.metadata
import json
import os
import pathlib
import signal
import socket
import sys
from abc import ABC, abstractmethod
from collections.abc import Callable, Mapping
from dataclasses import asdict, dataclass
from enum import StrEnum
from typing import ClassVar, TypedDict, TypeGuard

try:
    from jeepney import DBusAddress, Properties
    from jeepney.bus_messages import MatchRule, message_bus
    from jeepney.io.asyncio import Proxy as AsyncProxy, open_dbus_router

    _HAS_JEEPNEY = True
except ImportError:
    _HAS_JEEPNEY = False

try:
    __version__ = importlib.metadata.version("panafanpwr")
except importlib.metadata.PackageNotFoundError:
    __version__ = "unknown"

PERSISTS_NOTE = "persists until next profile change or resume"


# --- Data types --------------------------------------------------------------


@dataclass
class DaemonConfig:
    profile_backend: str
    platform_id_override: str
    allow_experimental: bool


@dataclass
class Response:
    ok: bool
    item: str
    value: str | dict[str, object]
    note: str = ""
    experimental: bool = False

    def encode(self) -> bytes:
        return (json.dumps(asdict(self)) + "\n").encode()


class AcpiError(Exception):
    def __init__(self, method: str, response: str) -> None:
        self.method = method
        self.response = response
        super().__init__(f"{response} (method: {method})")


class PlatformError(Exception):
    pass


class CommandName(StrEnum):
    POWER_MODE = "power-mode"
    POWER_MODES = "power-modes"
    FAN_PROFILE = "fan-profile"
    FAN_PROFILES = "fan-profiles"
    FAN_SPEED = "fan-speed"
    APPLY_PROFILE = "apply-system-power-profile"
    RESET = "reset"
    RESUME = "resume"
    STATUS = "status"


class Command(TypedDict):
    command: CommandName


class SystemPowerProfile(StrEnum):
    PERFORMANCE = "performance"
    BALANCED = "balanced"
    POWER_SAVER = "power-saver"


class TriggerSource(StrEnum):
    CLIENT = "client-request"
    STARTUP = "startup"
    SHUTDOWN = "shutdown"
    RESUME = "resume"
    RESET = "user-reset"
    PROFILE_BACKEND = "profile-backend"


# --- Logging -----------------------------------------------------------------


def _log(*parts: str) -> None:
    print("panafanpwrd:", *parts, flush=True)


def log_apply(
    *,
    item: str,
    value: str,
    source: TriggerSource | None = None,
    detail: str | None = None,
    system_power_profile: SystemPowerProfile | None = None,
) -> None:
    parts = [f"apply: {item}={value}"]
    if source is not None:
        trigger = f"{source}({detail})" if detail is not None else str(source)
        parts.append(f"trigger={trigger}")
    if system_power_profile is not None:
        parts.append(f"system-power-profile={system_power_profile}")
    _log(" ".join(parts))


def log_request(cmd: Command) -> None:
    _log(f"client: {json.dumps(cmd)}")


def log_daemon(msg: str) -> None:
    _log(f"daemon: {msg}")


# --- ACPI interface ----------------------------------------------------------


class Acpi:
    def __init__(self, path: pathlib.Path) -> None:
        self.path = path

    def call(self, method: str, *args: str) -> str:
        # ACPI access is intentionally synchronous. /proc/acpi/call round-trips
        # in microseconds, so blocking the event loop here is negligible. More
        # importantly, the daemon's apply methods are plain (non-async) functions
        # that never await between calls, so the single-threaded loop serializes
        # all hardware access: a multi-call sequence (e.g. SEFM then SEPL) runs
        # atomically with no client or profile-change callback interleaving.
        # Moving this onto a thread/executor would silently break that guarantee.
        payload = " ".join([method, *args])
        self.path.write_text(payload)
        result = self.path.read_text().rstrip("\0")
        log_result = " ".join(result.split()) or "(empty)"
        if result.startswith("Error:"):
            _log(f"acpi error: {payload}: {log_result}")
            raise AcpiError(method, result)
        _log(f"acpi: {payload} result={log_result}")
        return result


# --- Platform base class -----------------------------------------------------


class PowerModeConfig(TypedDict):
    description: str


class FanProfileConfig(TypedDict):
    description: str


@dataclass
class ProfileAction:
    power_mode: str | None = None
    fan_profile: str | None = None
    fan_speed: int | None = None


@dataclass
class PlatformResult:
    power_mode: str | None = None
    fan_profile: str | None = None
    fan_speed: int | None = None


@dataclass
class TransitionResult:
    power_mode: str
    system_power_profile: SystemPowerProfile | None = None
    fan_profile: str | None = None
    fan_speed: int | None = None


def validate_fan_action_exclusive(action: ProfileAction, loc: str) -> None:
    if action.fan_profile is not None and action.fan_speed is not None:
        raise PlatformError(f"{loc}: fan_profile and fan_speed are mutually exclusive")


def validate_fan_speed_range(action: ProfileAction, loc: str) -> None:
    if action.fan_speed is not None and not (0 <= action.fan_speed <= 100):
        raise PlatformError(f"{loc}: fan_speed must be 0–100")


class Platform(ABC):
    id: ClassVar[str]
    skus: ClassVar[list[str]]
    default_power_mode: ClassVar[str]
    power_modes: ClassVar[Mapping[str, PowerModeConfig]]
    fan_profiles: ClassVar[Mapping[str, FanProfileConfig]]
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]]
    experimental: ClassVar[bool] = False
    acpi: Acpi

    def __init_subclass__(cls, **kwargs: object) -> None:
        super().__init_subclass__(**kwargs)
        if "default_power_mode" in cls.__dict__ and "power_modes" in cls.__dict__:
            if cls.default_power_mode not in cls.power_modes:
                raise ValueError(
                    f"{cls.__name__}: default_power_mode {cls.default_power_mode!r} not in power_modes "
                    f"(available: {', '.join(cls.power_modes)})"
                )

    profile_actions: dict[SystemPowerProfile, ProfileAction] = {}

    def __init__(self, *, acpi: Acpi) -> None:
        self.acpi = acpi

    def configure(
        self, profile_actions: dict[SystemPowerProfile, ProfileAction]
    ) -> None:
        """Apply config-file profile overrides. Called after construction."""
        for system_power_profile, action in profile_actions.items():
            self.validate_profile_action(system_power_profile, action)
        self.profile_actions = profile_actions

    def validate_profile_action(
        self, system_power_profile: SystemPowerProfile, action: ProfileAction
    ) -> None:
        loc = f"[platform.{self.id}.profile.{system_power_profile}]"
        if action.power_mode is not None and action.power_mode not in self.power_modes:
            available = ", ".join(self.power_modes)
            raise PlatformError(
                f"{loc} power_mode {action.power_mode!r} not available (supported: {available})"
            )
        if (
            action.fan_profile is not None
            and action.fan_profile not in self.fan_profiles
        ):
            available = ", ".join(self.fan_profiles)
            raise PlatformError(
                f"{loc} fan_profile {action.fan_profile!r} not available (supported: {available})"
            )
        validate_fan_speed_range(action, loc)

    def resolve_power_mode(self, system_power_profile: SystemPowerProfile) -> str:
        action = self.profile_actions.get(system_power_profile)
        if action and action.power_mode is not None:
            return action.power_mode
        return self.default_profile_map.get(
            system_power_profile, self.default_power_mode
        )

    @abstractmethod
    def set_power_mode(self, name: str) -> PlatformResult: ...

    @abstractmethod
    def set_fan_profile(self, name: str) -> PlatformResult: ...

    @abstractmethod
    def set_fan_speed(self, value: int) -> PlatformResult: ...

    @abstractmethod
    def apply_system_power_profile(
        self, system_power_profile: SystemPowerProfile
    ) -> PlatformResult: ...


# --- Panasonic EC platform base -----------------------------------------------
#
# All Panasonic CF-series laptops observed so far (SV1, QV9, SR4, FV4) share
# the same EC interface: SEFM/SEPL for power modes, EC88 for fan profile
# selection, and TFN1._FSL for direct fan speed override. The only differences
# are the EC namespace path (PCI0 vs PC00) and the fan profile byte values
# written by REFM.
#
# Source: https://github.com/Mikejmoffitt/sr3-linux/issues/1, ACPI table analysis on
# CF-SV1S14KS (see research/CFSV1-2/).


class ECPowerMode(PowerModeConfig):
    sefm: str
    sepl: str


class ECFanProfile(FanProfileConfig):
    register: str


class PanasonicECPlatform(Platform):
    """Base for Panasonic CF-series platforms using the SEFM/SEPL/EC88/_FSL ACPI interface.

    Subclasses set _ec_path, _fsl_path, fan_profiles, power_modes, etc. The
    implementation methods are generic: they all delegate to the EC via
    _ec_path, except set_fan_speed which writes to _fsl_path directly.
    """

    _ec_path: ClassVar[str]
    _fsl_path: ClassVar[str]
    _fan_reg: ClassVar[tuple[str, str]] = ("0xB5", "0x79")
    power_modes: ClassVar[Mapping[str, ECPowerMode]]
    fan_profiles: ClassVar[Mapping[str, ECFanProfile]]

    def validate_profile_action(
        self, system_power_profile: SystemPowerProfile, action: ProfileAction
    ) -> None:
        super().validate_profile_action(system_power_profile, action)
        loc = f"[platform.{self.id}.profile.{system_power_profile}]"
        validate_fan_action_exclusive(action, loc)

    def _acpi_call(self, method_name: str, *args: str) -> None:
        self.acpi.call(f"{self._ec_path}.{method_name}", *args)

    def set_power_mode(self, name: str) -> PlatformResult:
        if name not in self.power_modes:
            raise PlatformError(
                f"power-mode {name!r} not available (supported: {', '.join(self.power_modes)})"
            )
        log_apply(item="power-mode", value=name)
        mode = self.power_modes[name]
        self.set_fan_speed(
            0
        )  # EC ignores fan profile (0x79) while FSL (0x77) is non-zero
        self._acpi_call("SEFM", mode["sefm"])
        self._acpi_call("SEPL", mode["sepl"])
        return PlatformResult(power_mode=name)

    def set_fan_profile(self, name: str) -> PlatformResult:
        if name not in self.fan_profiles:
            raise PlatformError(
                f"fan-profile {name!r} not available (supported: {', '.join(self.fan_profiles)})"
            )
        log_apply(item="fan-profile", value=name)
        self._acpi_call(
            "EC88", *self._fan_reg, self.fan_profiles[name]["register"], "0x00"
        )
        return PlatformResult(fan_profile=name)

    def set_fan_speed(self, value: int) -> PlatformResult:
        log_apply(item="fan-speed", value=str(value))
        self.acpi.call(self._fsl_path, str(value))
        return PlatformResult(fan_speed=value)

    def apply_system_power_profile(
        self, system_power_profile: SystemPowerProfile
    ) -> PlatformResult:
        result = self.set_power_mode(self.resolve_power_mode(system_power_profile))
        action = self.profile_actions.get(system_power_profile)
        if action:
            if action.fan_profile is not None:
                fan_result = self.set_fan_profile(action.fan_profile)
                return PlatformResult(
                    power_mode=result.power_mode, fan_profile=fan_result.fan_profile
                )
            elif action.fan_speed is not None:
                fan_result = self.set_fan_speed(action.fan_speed)
                return PlatformResult(
                    power_mode=result.power_mode, fan_speed=fan_result.fan_speed
                )
        return result


# --- CF-SV1 platform ---------------------------------------------------------


class CFSV1Platform(PanasonicECPlatform):
    """CF-SV1 (CFSV1-2). Fully tested on CF-SV1S14KS.

    Power modes (SEFM/SEPL) and fan profiles confirmed via ACPI table analysis
    and thermal benchmarks. See research/CFSV1-2/CF-SV1S14KS/README.md.
    """

    id = "CFSV1-2"
    skus = ["CF-SV1S14KS"]

    _ec_path = r"\_SB.PC00.LPCB.EC0"
    _fsl_path = f"{_ec_path}.TFN1._FSL"

    default_power_mode = "eco"
    power_modes: ClassVar[dict[str, ECPowerMode]] = {
        "perf": ECPowerMode(
            sefm="0x00", sepl="0x00", description="power limits unlocked, DPTF disabled"
        ),
        "eco": ECPowerMode(
            sefm="0x01", sepl="0x01", description="DPTF power limits active"
        ),
    }
    fan_profiles: ClassVar[dict[str, ECFanProfile]] = {
        "quiet": ECFanProfile(register="0x05", description="firmware eco-path curve"),
        "cool": ECFanProfile(register="0x00", description="firmware perf-path curve"),
    }
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]] = {
        SystemPowerProfile.PERFORMANCE: "perf",
        SystemPowerProfile.BALANCED: "eco",
        SystemPowerProfile.POWER_SAVER: "eco",
    }


# --- CF-QV9 platform (experimental) -------------------------------------------
#
# Source: https://github.com/Mikejmoffitt/sr3-linux/issues/1, comment by @mav- (2026-03-26).
# REFM in SSDT2 uses the same byte mapping as CF-SV1: 0x00 (perf), 0x05 (eco),
# 0x02 (S0i3). EC namespace is under PCI0 instead of PC00.
#
# SEFM/SEPL have NOT been tested on this hardware. Fan profile and fan speed
# control are reported working by @mav- but not tested with this tool.


class CFQV9Platform(PanasonicECPlatform):
    """CF-QV9. Based on community reports, not tested with this tool.

    REFM byte mapping is identical to CF-SV1. EC namespace uses PCI0.
    Source: https://github.com/Mikejmoffitt/sr3-linux/issues/1 (@mav-).
    """

    id = "CFQV9"
    skus: ClassVar[list[str]] = []

    _ec_path = r"\_SB.PCI0.LPCB.EC0"
    _fsl_path = f"{_ec_path}.TFN1._FSL"

    experimental: ClassVar[bool] = True

    default_power_mode = "eco"
    power_modes: ClassVar[dict[str, ECPowerMode]] = {
        "perf": ECPowerMode(
            sefm="0x00", sepl="0x00", description="power limits unlocked, DPTF disabled"
        ),
        "eco": ECPowerMode(
            sefm="0x01", sepl="0x01", description="DPTF power limits active"
        ),
    }
    fan_profiles: ClassVar[dict[str, ECFanProfile]] = {
        "quiet": ECFanProfile(register="0x05", description="firmware eco-path curve"),
        "cool": ECFanProfile(register="0x00", description="firmware perf-path curve"),
    }
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]] = {
        SystemPowerProfile.PERFORMANCE: "perf",
        SystemPowerProfile.BALANCED: "eco",
        SystemPowerProfile.POWER_SAVER: "eco",
    }


# --- CF-SV8 platform ---------------------------------------------------------
#
# Hardware validation: https://todo.sr.ht/~szern/panafanpwr/6 (~shishen, 2026-08).
# REFM uses the same byte mapping as CF-SV1/QV9:
#   CEFM==0 (perf) -> 0x00
#   CEFM!=0 (eco)  -> 0x05
#   S0i3           -> 0x02
# EC namespace is under PCI0.
# Fan-speed override path (PCI0.LPCB.EC0.TFN1._FSL via SEFD -> EC88) verified.


class CFSV8Platform(PanasonicECPlatform):
    """CF-SV8. Runtime-validated on a CF-SV8RDEETW by ~shishen.

    ACPI tables for CF-SV8RDDJVW contributed by ~deltacycle.
    REFM byte mapping is identical to CF-SV1/QV9. EC namespace uses PCI0.
    Source: https://todo.sr.ht/~szern/panafanpwr/6 (~shishen, ~deltacycle)
    """

    id = "CFSV8-2"
    skus: ClassVar[list[str]] = ["CF-SV8RDEETW", "CF-SV8RDDJVW"]

    _ec_path = r"\_SB.PCI0.LPCB.EC0"
    _fsl_path = f"{_ec_path}.TFN1._FSL"

    default_power_mode = "eco"
    power_modes: ClassVar[dict[str, ECPowerMode]] = {
        "perf": ECPowerMode(
            sefm="0x00", sepl="0x00", description="power limits unlocked, DPTF disabled"
        ),
        "eco": ECPowerMode(
            sefm="0x01", sepl="0x01", description="DPTF power limits active"
        ),
    }
    fan_profiles: ClassVar[dict[str, ECFanProfile]] = {
        "quiet": ECFanProfile(register="0x05", description="firmware eco-path curve"),
        "cool": ECFanProfile(register="0x00", description="firmware perf-path curve"),
    }
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]] = {
        SystemPowerProfile.PERFORMANCE: "perf",
        SystemPowerProfile.BALANCED: "eco",
        SystemPowerProfile.POWER_SAVER: "eco",
    }


# --- CF-SR4 platform -----------------------------------------------------------
#
# Source: https://github.com/Mikejmoffitt/sr3-linux/issues/1, comment by @mav- (2026-03-26).
# Hardware validation: https://todo.sr.ht/~szern/panafanpwr/7 (~taitimusic, 2026-07).
# REFM in SSDT2 uses a DIFFERENT byte mapping from CF-SV1/QV9:
#   CEFM==0 (perf) -> 0x00  (same)
#   CEFM!=0 (eco)  -> 0x02  (SV1/QV9 use 0x05)
#   S0i3           -> 0x05  (SV1/QV9 use 0x02)
# EC namespace is under PC00 (same as SV1).
#
# SEFM/SEPL eco path verified on hardware by ~taitimusic (SEFM 0x01 / SEPL 0x01).
# Perf path (SEFM 0x00 / SEPL 0x00) is DSDT-confirmed but not runtime-exercised.
# Fan-speed override path (PC00.LPCB.EC0.TFN1._FSL via SEFD -> EC88) verified.


class CFSR4Platform(PanasonicECPlatform):
    """CF-SR4. Hardware-validated on a CF-SR4-1 (i5-1335U) by ~taitimusic.

    REFM eco-path byte is 0x02 (not 0x05 like SV1/QV9). EC namespace uses PC00.
    Fan-speed override path: PC00.LPCB.EC0.TFN1._FSL (same as SV1, not the
    IETM relocation used by CF-SC6).
    Sources:
      - https://github.com/Mikejmoffitt/sr3-linux/issues/1 (@mav-)
      - https://todo.sr.ht/~szern/panafanpwr/7 (~taitimusic)
    """

    id = "CFSR4-1"
    skus: ClassVar[list[str]] = ["CF-SR4AD6AS"]

    _ec_path = r"\_SB.PC00.LPCB.EC0"
    _fsl_path = f"{_ec_path}.TFN1._FSL"

    default_power_mode = "eco"
    power_modes: ClassVar[dict[str, ECPowerMode]] = {
        "perf": ECPowerMode(
            sefm="0x00", sepl="0x00", description="power limits unlocked, DPTF disabled"
        ),
        "eco": ECPowerMode(
            sefm="0x01", sepl="0x01", description="DPTF power limits active"
        ),
    }
    fan_profiles: ClassVar[dict[str, ECFanProfile]] = {
        "quiet": ECFanProfile(register="0x02", description="firmware eco-path curve"),
        "cool": ECFanProfile(register="0x00", description="firmware perf-path curve"),
    }
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]] = {
        SystemPowerProfile.PERFORMANCE: "perf",
        SystemPowerProfile.BALANCED: "eco",
        SystemPowerProfile.POWER_SAVER: "eco",
    }


class CFSC6Platform(PanasonicECPlatform):
    """CF-SC6.
    Source: https://todo.sr.ht/~szern/panafanpwr/11 (~gonzalo).

    Shares SR4's REFM byte mapping and EC namespace (PC00) for SEFM/SEPL/EC88,
    but fan-speed override lives on a different device: IETM.TFN1._FSL instead
    of PC00.LPCB.EC0.TFN1._FSL.
    """

    id = "CFSC6-1"
    skus: ClassVar[list[str]] = []

    _ec_path = r"\_SB.PC00.LPCB.EC0"
    _fsl_path = r"\_SB.IETM.TFN1._FSL"

    default_power_mode = "eco"
    power_modes: ClassVar[dict[str, ECPowerMode]] = {
        "perf": ECPowerMode(
            sefm="0x00", sepl="0x00", description="power limits unlocked, DPTF disabled"
        ),
        "eco": ECPowerMode(
            sefm="0x01", sepl="0x01", description="DPTF power limits active"
        ),
    }
    fan_profiles: ClassVar[dict[str, ECFanProfile]] = {
        "quiet": ECFanProfile(register="0x02", description="firmware eco-path curve"),
        "cool": ECFanProfile(register="0x00", description="firmware perf-path curve"),
    }
    default_profile_map: ClassVar[dict[SystemPowerProfile, str]] = {
        SystemPowerProfile.PERFORMANCE: "perf",
        SystemPowerProfile.BALANCED: "eco",
        SystemPowerProfile.POWER_SAVER: "eco",
    }


_PLATFORMS: list[type[Platform]] = [
    CFSV1Platform,
    CFQV9Platform,
    CFSV8Platform,
    CFSR4Platform,
    CFSC6Platform,
]

DEFAULTS = {
    "daemon": {
        "profile_backend": "power-profiles-daemon",
        "platform_id_override": "",
        "allow_experimental": "false",
    },
}


# --- Commands ----------------------------------------------------------------


class FSLCommand(Command):
    value: int


class FanProfileCommand(Command):
    name: str


class PowerModeCommand(Command):
    name: str


class ApplyProfileCommand(Command):
    profile: str


def is_command(data: object) -> TypeGuard[Command]:
    return isinstance(data, dict) and data.get("command") in set(CommandName)


def is_fsl_command(cmd: Command) -> TypeGuard[FSLCommand]:
    return isinstance(cmd.get("value"), int) and not isinstance(cmd.get("value"), bool)


def is_fan_profile_command(cmd: Command) -> TypeGuard[FanProfileCommand]:
    return isinstance(cmd.get("name"), str)


def is_power_mode_command(cmd: Command) -> TypeGuard[PowerModeCommand]:
    return isinstance(cmd.get("name"), str)


def is_apply_profile_command(cmd: Command) -> TypeGuard[ApplyProfileCommand]:
    return isinstance(cmd.get("profile"), str)


class DaemonState(TypedDict):
    mode: str
    fan: str
    system_power_profile: str | None


# --- Profile backend ---------------------------------------------------------


class SystemPowerProfileBackendError(Exception):
    pass


class SystemPowerProfileBackend(ABC):
    name: ClassVar[str]
    follow_system_power_profile: bool = True

    def configure(self, parser: configparser.ConfigParser) -> None:
        """Apply config-file settings. Called after construction."""
        pass

    @abstractmethod
    async def get_active_system_power_profile(self) -> SystemPowerProfile: ...

    @abstractmethod
    async def watch(self, callback: Callable[[SystemPowerProfile], None]) -> None: ...


class PowerProfilesDaemonBackend(SystemPowerProfileBackend):
    name: ClassVar[str] = "power-profiles-daemon"

    def __init__(self) -> None:
        if not _HAS_JEEPNEY:
            raise SystemPowerProfileBackendError(
                "jeepney is not installed, install it or use profile_backend = manual"
            )
        self._address = DBusAddress(
            object_path="/org/freedesktop/UPower/PowerProfiles",
            bus_name="org.freedesktop.UPower.PowerProfiles",
            interface="org.freedesktop.UPower.PowerProfiles",
        )

    def configure(self, parser: configparser.ConfigParser) -> None:
        section = f"power-profile-backend.{self.name}"
        self.follow_system_power_profile = parser.getboolean(
            section,
            "follow_system_power_profile",
            fallback=True,
        )

    async def get_active_system_power_profile(self) -> SystemPowerProfile:
        try:
            async with open_dbus_router(bus="SYSTEM") as router:
                reply = await AsyncProxy(Properties(self._address), router).get(
                    "ActiveProfile"
                )
                raw = reply[0][1]
                try:
                    return SystemPowerProfile(raw)
                except ValueError:
                    raise SystemPowerProfileBackendError(
                        f"unknown system profile {raw!r}"
                    )
        except SystemPowerProfileBackendError:
            raise
        except Exception as e:
            raise SystemPowerProfileBackendError(
                f"could not read active profile from {self.name}: {e}"
            ) from e

    _WATCH_RETRY_INITIAL = 1.0
    _WATCH_RETRY_MAX = 30.0

    async def watch(self, callback: Callable[[SystemPowerProfile], None]) -> None:
        match_rule = MatchRule(
            type="signal",
            interface="org.freedesktop.DBus.Properties",
            member="PropertiesChanged",
            path=self._address.object_path,
        )
        log_daemon(f"watching {self.name} for ActiveProfile changes")
        retry_delay = self._WATCH_RETRY_INITIAL
        while True:
            try:
                async with open_dbus_router(bus="SYSTEM") as router:
                    await AsyncProxy(message_bus, router).AddMatch(match_rule)
                    retry_delay = self._WATCH_RETRY_INITIAL
                    props_proxy = AsyncProxy(Properties(self._address), router)
                    with router.filter(match_rule, bufsize=10) as queue:
                        while True:
                            msg = await queue.get()
                            interface_name, changed, invalidated = msg.body
                            if interface_name != self._address.interface:
                                continue
                            if "ActiveProfile" in changed:
                                profile_str = changed["ActiveProfile"][1]
                            elif "ActiveProfile" in invalidated:
                                try:
                                    reply = await props_proxy.get("ActiveProfile")
                                except Exception as e:
                                    log_daemon(
                                        f"warning: could not re-read ActiveProfile: {e}, "
                                        "skipping signal"
                                    )
                                    continue
                                profile_str = reply[0][1]
                            else:
                                continue
                            try:
                                callback(SystemPowerProfile(profile_str))
                            except ValueError:
                                log_daemon(
                                    f"warning: unknown system profile {profile_str!r}, ignoring"
                                )
                            except Exception as e:
                                log_daemon(
                                    f"warning: profile change callback failed: {e}, "
                                    "continuing to watch"
                                )
            except asyncio.CancelledError:
                raise
            except Exception as e:
                log_daemon(
                    f"warning: {self.name} watch disconnected: {e}, "
                    f"retrying in {retry_delay:.0f}s"
                )
                await asyncio.sleep(retry_delay)
                retry_delay = min(retry_delay * 2, self._WATCH_RETRY_MAX)


class ManualBackend(SystemPowerProfileBackend):
    name: ClassVar[str] = "manual"
    follow_system_power_profile: bool = False

    async def get_active_system_power_profile(self) -> SystemPowerProfile:
        raise SystemPowerProfileBackendError(
            "manual mode, no system power profile backend"
        )

    async def watch(self, callback: Callable[[SystemPowerProfile], None]) -> None:
        log_daemon("manual mode, not watching for profile changes")
        await asyncio.Event().wait()


PROFILE_BACKENDS: dict[str, type[SystemPowerProfileBackend]] = {
    "power-profiles-daemon": PowerProfilesDaemonBackend,
    "manual": ManualBackend,
}


# --- Daemon ------------------------------------------------------------------


class Daemon:
    def __init__(
        self,
        *,
        cfg: DaemonConfig,
        platform: Platform,
        profile_backend: SystemPowerProfileBackend,
    ) -> None:
        self.cfg = cfg
        self.platform = platform
        self.profile_backend = profile_backend
        self.state: DaemonState = {
            "mode": platform.default_power_mode,
            "fan": "auto",
            "system_power_profile": None,
        }

    # --- State transitions ----------------------------------------------------

    def apply_power_mode(
        self,
        name: str,
        *,
        source: TriggerSource | None = None,
        detail: str | None = None,
        system_power_profile: SystemPowerProfile | None = None,
    ) -> None:
        log_apply(
            item="power-mode",
            value=name,
            source=source,
            detail=detail,
            system_power_profile=system_power_profile,
        )
        self.platform.set_power_mode(name)
        self.state["mode"] = name
        self.state["fan"] = "auto"

    def apply_fan_profile(
        self,
        name: str,
        *,
        source: TriggerSource | None = None,
        detail: str | None = None,
        system_power_profile: SystemPowerProfile | None = None,
    ) -> None:
        log_apply(
            item="fan-profile",
            value=name,
            source=source,
            detail=detail,
            system_power_profile=system_power_profile,
        )
        self.platform.set_fan_profile(name)
        self.state["fan"] = f"auto:{name}"

    def apply_system_power_profile(
        self,
        system_power_profile: SystemPowerProfile,
        *,
        source: TriggerSource,
        detail: str | None = None,
    ) -> TransitionResult:
        log_apply(
            item="system-power-profile",
            value=system_power_profile,
            source=source,
            detail=detail,
        )
        platform_result = self.platform.apply_system_power_profile(system_power_profile)
        power_mode = platform_result.power_mode or self.platform.resolve_power_mode(
            system_power_profile
        )
        result = TransitionResult(
            power_mode=power_mode,
            system_power_profile=system_power_profile,
            fan_profile=platform_result.fan_profile,
            fan_speed=platform_result.fan_speed,
        )
        self.state["mode"] = power_mode
        if platform_result.fan_profile:
            self.state["fan"] = f"auto:{platform_result.fan_profile}"
        elif platform_result.fan_speed is not None:
            self.state["fan"] = f"override:{platform_result.fan_speed}"
        else:
            self.state["fan"] = "auto"
        self.state["system_power_profile"] = system_power_profile
        return result

    # --- Command dispatch -----------------------------------------------------

    async def dispatch(self, cmd: Command) -> Response:
        try:
            resp = await self._dispatch(cmd)
        except AcpiError as e:
            resp = Response(ok=False, item="acpi", value=e.method, note=e.response)
        except PlatformError as e:
            resp = Response(ok=False, item="command", value=cmd["command"], note=str(e))
        resp.experimental = self.platform.experimental
        return resp

    async def _dispatch(self, cmd: Command) -> Response:
        match cmd["command"]:
            case "power-mode":
                if not is_power_mode_command(cmd):
                    return Response(
                        ok=False,
                        item="power-mode",
                        value="",
                        note="name must be a string",
                    )
                name = cmd["name"]
                if name not in self.platform.power_modes:
                    available = ", ".join(self.platform.power_modes)
                    return Response(
                        ok=False,
                        item="power-mode",
                        value=name,
                        note=f"unknown power mode (available: {available})",
                    )
                self.apply_power_mode(name, source=TriggerSource.CLIENT)
                return Response(ok=True, item="power-mode", value=name)
            case "power-modes":
                return Response(
                    ok=True,
                    item="power-modes",
                    value={
                        n: c["description"]
                        for n, c in self.platform.power_modes.items()
                    },
                    note=(
                        "experimental, untested on this hardware"
                        if self.platform.experimental
                        else ""
                    ),
                )
            case "fan-profile":
                if not is_fan_profile_command(cmd):
                    return Response(
                        ok=False,
                        item="fan-profile",
                        value="",
                        note="name must be a string",
                    )
                self.apply_fan_profile(cmd["name"], source=TriggerSource.CLIENT)
                return Response(
                    ok=True, item="fan-profile", value=cmd["name"], note=PERSISTS_NOTE
                )
            case "fan-profiles":
                return Response(
                    ok=True,
                    item="fan-profiles",
                    value={
                        n: c["description"]
                        for n, c in self.platform.fan_profiles.items()
                    },
                )
            case "fan-speed":
                if not is_fsl_command(cmd):
                    return Response(
                        ok=False,
                        item="fan-speed",
                        value="",
                        note="value must be an integer",
                    )
                value = cmd["value"]
                if not 0 <= value <= 100:
                    return Response(
                        ok=False,
                        item="fan-speed",
                        value=str(value),
                        note="value must be 0–100",
                    )
                self.platform.set_fan_speed(value)
                log_apply(
                    item="fan-override",
                    value=str(cmd["value"]),
                    source=TriggerSource.CLIENT,
                )
                self.state["fan"] = f"override:{value}"
                return Response(
                    ok=True,
                    item="fan-override",
                    value=str(value),
                    note=PERSISTS_NOTE,
                )
            case "reset" | "resume":
                source = (
                    TriggerSource.RESUME
                    if cmd["command"] == "resume"
                    else TriggerSource.RESET
                )
                try:
                    system_power_profile = (
                        await self.profile_backend.get_active_system_power_profile()
                    )
                    result = self.apply_system_power_profile(
                        system_power_profile, source=source
                    )
                    return Response(
                        ok=True,
                        item="power-mode",
                        value=result.power_mode,
                        note=f"from {result.system_power_profile}",
                    )
                except SystemPowerProfileBackendError as e:
                    log_daemon(
                        f"warning: {e}, defaulting to {self.platform.default_power_mode}"
                    )
                    self.apply_power_mode(
                        self.platform.default_power_mode, source=source
                    )
                    return Response(
                        ok=True,
                        item="power-mode",
                        value=self.platform.default_power_mode,
                        note=f"{self.profile_backend.name} unavailable",
                    )
            case "apply-system-power-profile":
                if not is_apply_profile_command(cmd):
                    return Response(
                        ok=False,
                        item="apply-system-power-profile",
                        value="",
                        note="profile must be a string",
                    )
                try:
                    system_power_profile = SystemPowerProfile(cmd["profile"])
                except ValueError:
                    valid = ", ".join(SystemPowerProfile)
                    return Response(
                        ok=False,
                        item="apply-system-power-profile",
                        value=cmd["profile"],
                        note=f"unknown profile (valid: {valid})",
                    )
                result = self.apply_system_power_profile(
                    system_power_profile, source=TriggerSource.CLIENT
                )
                return Response(
                    ok=True,
                    item="power-mode",
                    value=result.power_mode,
                    note=f"settings for {result.system_power_profile} applied (test only, real profile unchanged, reverts on next profile change)",
                )
            case "status":
                profile_actions = self.platform.profile_actions
                status = dict(self.state)
                if profile_actions:
                    status["profile_config"] = {
                        str(sp): {
                            k: v
                            for k, v in [
                                ("power_mode", a.power_mode),
                                ("fan_profile", a.fan_profile),
                                ("fan_speed", a.fan_speed),
                            ]
                            if v is not None
                        }
                        for sp, a in profile_actions.items()
                    }
                return Response(ok=True, item="status", value=status)
            case _:
                return Response(
                    ok=False,
                    item="command",
                    value=cmd["command"],
                    note="unknown command",
                )

    # --- Socket server --------------------------------------------------------

    async def handle_client(
        self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter
    ) -> None:
        try:
            try:
                line = await asyncio.wait_for(reader.readline(), timeout=5)
            except ValueError:
                # request exceeded StreamReader's buffer limit without a newline
                response = Response(
                    ok=False, item="command", value="", note="request too long"
                )
                writer.write(response.encode())
                await writer.drain()
                return
            try:
                data = json.loads(line)
            except json.JSONDecodeError:
                response = Response(
                    ok=False, item="command", value="", note="invalid JSON"
                )
            else:
                if not is_command(data):
                    response = Response(
                        ok=False,
                        item="command",
                        value="",
                        note="expected {command: str}",
                    )
                else:
                    log_request(data)
                    response = await self.dispatch(data)
            writer.write(response.encode())
            await writer.drain()
        except asyncio.TimeoutError:
            pass
        except (ConnectionResetError, BrokenPipeError):
            pass
        finally:
            writer.close()
            try:
                await writer.wait_closed()
            except (ConnectionResetError, BrokenPipeError):
                pass

    def on_profile_change(self, profile: SystemPowerProfile) -> None:
        self.apply_system_power_profile(
            profile,
            source=TriggerSource.PROFILE_BACKEND,
            detail=self.profile_backend.name,
        )

    def _restore_default(self, reason: str) -> None:
        log_daemon(f"{reason}, restoring default power mode")
        try:
            self.apply_power_mode(
                self.platform.default_power_mode, source=TriggerSource.SHUTDOWN
            )
        except Exception as e:
            log_daemon(f"warning: failed to restore default power mode: {e}")

    async def serve(
        self, socket_path: str, *, require_systemd_socket_activation: bool = False
    ) -> None:
        listen_fds = int(os.environ.get("LISTEN_FDS", 0))
        if require_systemd_socket_activation and not listen_fds:
            log_daemon(
                "error: --require-systemd-socket-activation set but no listening "
                "socket was passed (LISTEN_FDS unset); refusing to self-bind"
            )
            raise SystemExit(1)

        try:
            try:
                system_power_profile = (
                    await self.profile_backend.get_active_system_power_profile()
                )
                self.apply_system_power_profile(
                    system_power_profile, source=TriggerSource.STARTUP
                )
            except SystemPowerProfileBackendError as e:
                log_daemon(
                    f"warning: {e}, defaulting to {self.platform.default_power_mode}"
                )
                self.apply_power_mode(
                    self.platform.default_power_mode, source=TriggerSource.STARTUP
                )

            if listen_fds:
                sock = socket.fromfd(3, socket.AF_UNIX, socket.SOCK_STREAM)
                sock.setblocking(False)
                server = await asyncio.start_unix_server(self.handle_client, sock=sock)
                log_daemon("using systemd socket activation")
            else:
                pathlib.Path(socket_path).parent.mkdir(parents=True, exist_ok=True)
                try:
                    os.unlink(socket_path)
                except FileNotFoundError:
                    pass
                server = await asyncio.start_unix_server(
                    self.handle_client, socket_path
                )
                os.chmod(socket_path, 0o666)

            loop = asyncio.get_running_loop()
            stop: asyncio.Future[None] = loop.create_future()

            def shutdown(sig: signal.Signals) -> None:
                if not stop.done():
                    self._restore_default(sig.name)
                    stop.set_result(None)

            loop.add_signal_handler(signal.SIGTERM, shutdown, signal.SIGTERM)
            loop.add_signal_handler(signal.SIGINT, shutdown, signal.SIGINT)

            async with server:
                tasks = (
                    [
                        asyncio.create_task(
                            self.profile_backend.watch(self.on_profile_change)
                        )
                    ]
                    if self.profile_backend.follow_system_power_profile
                    else []
                )
                await stop
                for t in tasks:
                    t.cancel()
                    try:
                        await t
                    except asyncio.CancelledError:
                        pass
        except BaseException as e:
            self._restore_default(f"error: {e!r}")
            raise


# --- Startup -----------------------------------------------------------------


def load_config(
    config_path: pathlib.Path,
) -> tuple[DaemonConfig, configparser.ConfigParser]:
    parser = configparser.ConfigParser(inline_comment_prefixes=("#",))
    for section, values in DEFAULTS.items():
        parser[section] = values

    if config_path.exists():
        parser.read(config_path)
        log_daemon(f"loaded config {config_path}")
    else:
        log_daemon("no config found, using defaults:")
        for section, values in DEFAULTS.items():
            for key, val in values.items():
                if val:
                    _log(f"  [{section}] {key} = {val}")

    cfg = DaemonConfig(
        profile_backend=parser.get("daemon", "profile_backend").strip(),
        platform_id_override=parser.get("daemon", "platform_id_override").strip(),
        allow_experimental=parser.getboolean("daemon", "allow_experimental"),
    )
    return cfg, parser


def configure_platform(platform: Platform, parser: configparser.ConfigParser) -> None:
    prefix = f"platform.{platform.id}.profile."
    profile_actions: dict[SystemPowerProfile, ProfileAction] = {}
    for section in parser.sections():
        if not section.startswith(prefix):
            continue
        raw_profile = section[len(prefix) :]
        try:
            system_power_profile = SystemPowerProfile(raw_profile)
        except ValueError:
            sys.exit(
                f"panafanpwrd: [{section}]: {raw_profile!r} is not a valid system profile "
                f"(valid: {', '.join(SystemPowerProfile)})"
            )
        fan_speed_raw = parser.get(section, "fan_speed", fallback=None)
        if fan_speed_raw is not None:
            try:
                fan_speed = int(fan_speed_raw)
            except ValueError:
                sys.exit(
                    f"panafanpwrd: [{section}]: fan_speed must be an integer, got {fan_speed_raw!r}"
                )
        else:
            fan_speed = None
        profile_actions[system_power_profile] = ProfileAction(
            power_mode=parser.get(section, "power_mode", fallback=None),
            fan_profile=parser.get(section, "fan_profile", fallback=None),
            fan_speed=fan_speed,
        )
    try:
        platform.configure(profile_actions)
    except PlatformError as e:
        sys.exit(f"panafanpwrd: config error: {e}")


PLATFORM_ID_REGISTRY: dict[str, type[Platform]] = {cls.id: cls for cls in _PLATFORMS}


def _check_tested_sku(*, platform: Platform, product_sku_path: pathlib.Path) -> None:
    """Best-effort: warn if the detected SKU isn't in the platform's tested list."""
    try:
        sku = product_sku_path.read_text().strip()
    except OSError:
        log_daemon(f"sku=unknown path={product_sku_path}")
        return
    log_daemon(f"sku={sku} path={product_sku_path}")
    if sku not in platform.skus:
        log_daemon(
            f"warning: untested SKU {sku!r} on platform {platform.id} — "
            f"please report results to https://todo.sr.ht/~szern/panafanpwr"
        )


def check_platform(
    *,
    product_name_path: pathlib.Path,
    product_sku_path: pathlib.Path,
    acpi: Acpi,
    cfg: DaemonConfig,
    config_path: pathlib.Path,
) -> Platform:
    if cfg.platform_id_override:
        if cfg.platform_id_override not in PLATFORM_ID_REGISTRY:
            known = ", ".join(PLATFORM_ID_REGISTRY)
            sys.exit(
                f"panafanpwrd: platform_id_override {cfg.platform_id_override!r} not found (known: {known})"
            )
        log_daemon(f"platform={cfg.platform_id_override} (from config)")
        platform = PLATFORM_ID_REGISTRY[cfg.platform_id_override](acpi=acpi)
    else:
        try:
            detected = product_name_path.read_text().strip()
        except OSError:
            sys.exit(
                f"panafanpwrd: could not read {product_name_path} — set platform_id_override in {config_path}"
            )
        log_daemon(f"product-name={detected} path={product_name_path}")

        if detected not in PLATFORM_ID_REGISTRY:
            known = ", ".join(PLATFORM_ID_REGISTRY)
            sys.exit(
                f"panafanpwrd: unsupported model {detected!r} (known: {known}) — set platform_id_override in {config_path}"
            )

        platform = PLATFORM_ID_REGISTRY[detected](acpi=acpi)

    _check_tested_sku(platform=platform, product_sku_path=product_sku_path)

    if platform.experimental and not cfg.allow_experimental:
        sys.exit(
            f"panafanpwrd: platform {platform.id!r} is experimental — untested on this hardware.\n"
            f"  To enable, set allow_experimental = true in {config_path}.\n"
            f"  Please report results (working or not) to https://todo.sr.ht/~szern/panafanpwr"
        )

    if platform.experimental:
        log_daemon(
            f"warning: platform {platform.id} is experimental — untested on this hardware, "
            f"report results to https://todo.sr.ht/~szern/panafanpwr"
        )

    return platform


def main() -> None:
    parser = argparse.ArgumentParser(description="Panasonic laptop power & fan daemon")
    parser.add_argument(
        "--version", action="version", version=f"%(prog)s {__version__}"
    )
    parser.add_argument(
        "--socket",
        default="/run/panafanpwr/panafanpwr.sock",
        metavar="PATH",
        help="Unix socket path (default: /run/panafanpwr/panafanpwr.sock)",
    )
    parser.add_argument(
        "--product-name-path",
        default="/sys/class/dmi/id/product_name",
        metavar="PATH",
        help="DMI product name sysfs path (default: /sys/class/dmi/id/product_name)",
    )
    parser.add_argument(
        "--product-sku-path",
        default="/sys/class/dmi/id/product_sku",
        metavar="PATH",
        help="DMI product SKU sysfs path (default: /sys/class/dmi/id/product_sku)",
    )
    parser.add_argument(
        "--acpi-path",
        default="/proc/acpi/call",
        metavar="PATH",
        help="acpi_call interface path (default: /proc/acpi/call)",
    )
    parser.add_argument(
        "--config",
        default="/etc/panafanpwrd.conf",
        metavar="PATH",
        help="config file path (default: /etc/panafanpwrd.conf)",
    )
    parser.add_argument(
        "--require-systemd-socket-activation",
        action="store_true",
        help="exit instead of self-binding if systemd passed no listening socket",
    )
    args = parser.parse_args()

    config_path = pathlib.Path(args.config)
    acpi_path = pathlib.Path(args.acpi_path)
    if not acpi_path.exists():
        sys.exit(
            f"panafanpwrd: {acpi_path} not found — is the acpi_call module loaded?"
        )
    acpi = Acpi(acpi_path)

    log_daemon(f"version={__version__}")
    cfg, raw_config = load_config(config_path)
    platform = check_platform(
        product_name_path=pathlib.Path(args.product_name_path),
        product_sku_path=pathlib.Path(args.product_sku_path),
        acpi=acpi,
        cfg=cfg,
        config_path=config_path,
    )
    configure_platform(platform, raw_config)

    backend_cls = PROFILE_BACKENDS.get(cfg.profile_backend)
    if backend_cls is None:
        known = ", ".join(PROFILE_BACKENDS)
        sys.exit(
            f"panafanpwrd: unknown profile_backend {cfg.profile_backend!r} "
            f"(valid: {known})"
        )
    log_daemon(f"profile_backend={cfg.profile_backend}")

    try:
        backend = backend_cls()
    except SystemPowerProfileBackendError as e:
        sys.exit(f"panafanpwrd: {e}")
    backend.configure(raw_config)

    asyncio.run(
        Daemon(cfg=cfg, platform=platform, profile_backend=backend).serve(
            args.socket,
            require_systemd_socket_activation=args.require_systemd_socket_activation,
        )
    )


if __name__ == "__main__":
    main()
