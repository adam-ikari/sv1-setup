#!/usr/bin/env python3
# Copyright (C) 2026 szern <szern@aporianet.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""panafanpwr - Panasonic laptop power and fan control."""

import argparse
import importlib.metadata
import json
import os
import socket
import sys
from functools import partial
from typing import NoReturn

try:
    __version__ = importlib.metadata.version("panafanpwr")
except importlib.metadata.PackageNotFoundError:
    __version__ = "unknown"


def _die(msg: str) -> NoReturn:
    sys.exit(f"panafanpwr: {msg}")


def _display(resp: dict) -> None:
    value = resp["value"]
    if isinstance(value, dict):
        for k, v in value.items():
            print(f"{k}: {v}")
    else:
        out = str(value)
        if resp.get("note", ""):
            out += f" ({resp['note']})"
        print(out)


def _list_available(resp: dict, title: str) -> None:
    print(f"Available {title}:")
    for name, desc in resp["value"].items():
        print(f"  {name:<10} {desc}")
    if resp.get("note", ""):
        print(f"  note: {resp['note']}")


def send(msg: dict, socket_path: str) -> dict:
    try:
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as s:
            s.connect(socket_path)
            s.sendall((json.dumps(msg) + "\n").encode())
            s.shutdown(socket.SHUT_WR)
            with s.makefile() as f:
                raw = f.readline()
                try:
                    return json.loads(raw)
                except json.JSONDecodeError:
                    _die(f"unexpected response from daemon: {raw.strip()}")
    except (FileNotFoundError, ConnectionRefusedError):
        _die("not running")
    except PermissionError:
        _die("permission denied (socket not accessible)")


def _send(args, msg: dict, display=_display) -> None:
    resp = send(msg, args.socket)
    if args.json:
        print(json.dumps(resp, indent=2))
        sys.exit(0 if resp["ok"] else 1)
    if not resp["ok"]:
        _die(f"error: {resp.get('note', '') or resp['value']}")
    display(resp)
    if resp.get("experimental"):
        print(
            "\nThis platform is experimental. Please report results to "
            "https://todo.sr.ht/~szern/panafanpwr",
            file=sys.stderr,
        )


def _fan_speed_value(raw: str) -> int:
    try:
        value = int(raw)
    except ValueError:
        raise argparse.ArgumentTypeError(f"must be an integer, got {raw!r}")
    if not 0 <= value <= 100:
        raise argparse.ArgumentTypeError(f"must be 0\u2013100, got {value}")
    return value


def cmd_power_mode(args) -> None:
    if args.name is None:
        _send(
            args,
            {"command": "power-modes"},
            lambda r: _list_available(r, "power modes"),
        )
    else:
        _send(args, {"command": "power-mode", "name": args.name})


def cmd_fan_profile(args) -> None:
    if args.name is None:
        _send(
            args,
            {"command": "fan-profiles"},
            lambda r: _list_available(r, "fan profiles"),
        )
    else:
        _send(args, {"command": "fan-profile", "name": args.name})


def cmd_fan_speed(args) -> None:
    _send(args, {"command": "fan-speed", "value": args.value})


def cmd_reset(args) -> None:
    _send(args, {"command": "resume" if args.resume else "reset"})


def cmd_status(args) -> None:
    _send(args, {"command": "status"})


def cmd_apply_profile(args) -> None:
    _send(args, {"command": "apply-system-power-profile", "profile": args.profile})


def main() -> None:
    common = argparse.ArgumentParser(add_help=False)
    common.add_argument("--json", action="store_true", help="print response as JSON")
    common.add_argument(
        "--socket",
        default=os.environ.get("PANAFANPWR_SOCKET", "/run/panafanpwr/panafanpwr.sock"),
        metavar="PATH",
        help="daemon socket path (default: $PANAFANPWR_SOCKET or /run/panafanpwr/panafanpwr.sock)",
    )

    parser = argparse.ArgumentParser(
        description="Panasonic laptop power and fan control\n\n"
        "To change the system power profile, use power-profiles-daemon:\n"
        "  powerprofilesctl set performance|balanced|power-saver",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--version", action="version", version=f"%(prog)s {__version__}"
    )

    sub = parser.add_subparsers(dest="command", metavar="command")
    add_cmd = partial(sub.add_parser, parents=[common])

    power_mode = add_cmd(
        "power-mode", help="set power mode (omit name to list available)"
    )
    power_mode.add_argument("name", nargs="?", metavar="name")
    power_mode.set_defaults(func=cmd_power_mode)

    reset = add_cmd(
        "reset", help="reapply settings for the current system power profile"
    )
    reset.add_argument(
        "--resume",
        action="store_true",
        help="log as a post-resume restore instead of a manual reset",
    )
    reset.set_defaults(func=cmd_reset)

    status = add_cmd("status", help="show current mode and fan state")
    status.set_defaults(func=cmd_status)

    fan_profile = add_cmd(
        "fan-profile", help="set fan curve by name (omit name to list available)"
    )
    fan_profile.add_argument("name", nargs="?", metavar="name")
    fan_profile.set_defaults(func=cmd_fan_profile)

    fan_speed = add_cmd(
        "fan-speed", help="set fan speed manually (0=release to auto, 100=full)"
    )
    fan_speed.add_argument("value", type=_fan_speed_value, metavar="0-100")
    fan_speed.set_defaults(func=cmd_fan_speed)

    apply_profile = add_cmd(
        "apply-system-power-profile",
        help="simulate a system profile change (for testing platform config)",
    )
    apply_profile.add_argument(
        "profile",
        metavar="profile",
        choices=["performance", "balanced", "power-saver"],
    )
    apply_profile.set_defaults(func=cmd_apply_profile)

    args = parser.parse_args()

    if args.command is None:
        parser.print_help()
        sys.exit(0)

    args.func(args)


if __name__ == "__main__":
    main()
