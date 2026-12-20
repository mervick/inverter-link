#!/usr/bin/env python3
"""Create a local, gitignored ESP-NOW pairing configuration."""
import argparse
import os
from pathlib import Path
import re
import secrets


def parse_mac(value):
    if not re.fullmatch(r"(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}", value):
        raise argparse.ArgumentTypeError("MAC must be AA:BB:CC:DD:EE:FF")
    data = bytes.fromhex(value.replace(":", ""))
    if not any(data) or data[0] & 1:
        raise argparse.ArgumentTypeError("MAC must be a nonzero unicast address")
    return data


def cpp_bytes(data):
    return "{" + ", ".join(f"0x{b:02X}" for b in data) + "}"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("station_mac", type=parse_mac)
    parser.add_argument("ats_mac", type=parse_mac)
    parser.add_argument("--enable-relay", action="store_true",
                        help="Enable GPIO output for disconnected low-voltage bench testing")
    parser.add_argument("--channel", type=int, choices=range(1, 14), default=1)
    args = parser.parse_args()
    if args.station_mac == args.ats_mac:
        parser.error("station and ATS must have different MAC addresses")
    path = Path(__file__).resolve().parents[1] / "include" / "ats_config.local.h"
    data = "\n".join([
        "#pragma once",
        "// Private pairing configuration. Never commit or share this file.",
        "#define ATS_CONFIGURED 1",
        f"#define ATS_STATION_MAC {cpp_bytes(args.station_mac)}",
        f"#define ATS_RECEIVER_MAC {cpp_bytes(args.ats_mac)}",
        f"#define ATS_PMK {cpp_bytes(secrets.token_bytes(16))}",
        f"#define ATS_LMK {cpp_bytes(secrets.token_bytes(16))}",
        f"#define ATS_RELAY_ENABLED {int(args.enable_relay)}",
        f"#define ATS_CHANNEL {args.channel}",
        "",
    ])
    try:
        # Never silently rotate the keys in an existing configuration.
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        parser.error(f"{path} already exists; edit it to preserve the keys")
    with os.fdopen(fd, "w") as stream:
        stream.write(data)
    print(f"Pairing saved in {path} (keys not printed).")
    print("Relay output:", "ENABLED (bench test only)" if args.enable_relay else "DISABLED (dry run)")
    print("Use the same configuration when building both devices.")


if __name__ == "__main__":
    main()
