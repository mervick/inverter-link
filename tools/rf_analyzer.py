#!/usr/bin/env python3
"""Record and inspect raw CC1101 pulse captures from Inverter Link."""

import argparse
from collections import Counter
from datetime import datetime, timezone
from difflib import SequenceMatcher
import json
from pathlib import Path
import sys
import threading
import time


def signature(pulses, quantum=100):
    return tuple((1 if pulse > 0 else -1, round(abs(pulse) / quantum)) for pulse in pulses)


def capture_summary(event):
    pulses = event.get("pulses_us", [])
    total_us = sum(abs(pulse) for pulse in pulses)
    return (
        f"{event.get('frequency_mhz', '?')} MHz "
        f"{event.get('modulation', '?').upper()} | "
        f"{len(pulses)} pulses | {total_us / 1000:.1f} ms"
        f"{' | TRUNCATED' if event.get('truncated') else ''}"
    )


def analyze(path):
    events = [json.loads(line) for line in Path(path).read_text().splitlines() if line.strip()]
    captures = [event for event in events if event.get("type") == "capture"]
    print(f"Captured bursts: {len(captures)}")
    for (frequency, modulation), count in sorted(
        Counter((event.get("frequency_mhz"), event.get("modulation")) for event in captures).items()
    ):
        print(f"  {frequency} MHz {modulation}: {count} bursts")

    groups = []
    for index, capture in enumerate(captures, 1):
        if capture.get("truncated"):
            print(f"#{index}: {capture_summary(capture)}")
            continue
        key = (capture.get("frequency_mhz"), capture.get("modulation"))
        sig = signature(capture.get("pulses_us", []))
        group = next(
            (group for group in groups if group["key"] == key
             and SequenceMatcher(None, sig, group["signature"], autojunk=False).ratio() >= 0.85),
            None,
        )
        if group is None:
            group = {"key": key, "signature": sig, "members": []}
            groups.append(group)
        group["members"].append(index)
        print(f"#{index}: {capture_summary(capture)} -> group {groups.index(group) + 1}")

    for number, group in enumerate(groups, 1):
        print(f"Group {number}: captures {', '.join(map(str, group['members']))}")
    print("Grouping is approximate; it does not identify or decode rolling-code protocols.")


def _stdin_commands(port):
    try:
        for line in sys.stdin:
            if line.strip():
                port.write(line.strip().encode("ascii") + b"\n")
    except (OSError, UnicodeError):
        pass


def record(args):
    try:
        import serial
    except ImportError:
        raise SystemExit("Install pyserial: python -m pip install -r tools/requirements.txt")

    filename = args.output or (
        "captures/" + datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ") + ".jsonl"
    )
    output = Path(filename)
    output.parent.mkdir(parents=True, exist_ok=True)

    with serial.Serial(args.port, args.baud, timeout=1) as port, output.open("a", encoding="utf-8") as log:
        print(f"Port: {port.port} | Saving JSONL: {output} | Ctrl+C to stop", flush=True)
        time.sleep(1.5)
        for command in [f"freq {args.frequency}" if args.frequency else None,
                        f"mode {args.mode}" if args.mode else None,
                        "status"]:
            if command:
                port.write((command + "\n").encode("ascii"))
        if args.interactive:
            print("Enter receiver commands, e.g. freq 868.35, mode fsk, bw 270, status.")
            threading.Thread(target=_stdin_commands, args=(port,), daemon=True).start()
        try:
            while True:
                line = port.readline().decode("utf-8", errors="replace").strip()
                if not line:
                    continue
                try:
                    event = json.loads(line)
                    if not isinstance(event, dict):
                        raise ValueError("Not a JSON object")
                except (ValueError, json.JSONDecodeError):
                    event = {"type": "log", "message": line}
                event["captured_at"] = datetime.now(timezone.utc).isoformat()
                log.write(json.dumps(event, ensure_ascii=False) + "\n")
                log.flush()
                if event["type"] == "capture":
                    print("CAPTURE " + capture_summary(event), flush=True)
                elif event["type"] == "overflow":
                    print(f"WARNING: lost {event.get('dropped_edges')} edges", flush=True)
                else:
                    print(f"[{event['type']}] {event.get('message') or json.dumps(event)}", flush=True)
        except KeyboardInterrupt:
            print(f"\nSaved: {output}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    capture = commands.add_parser("record", help="Show live captures and save raw JSONL")
    capture.add_argument("--port", required=True, help="Serial port, e.g. /dev/ttyACM0")
    capture.add_argument("--baud", type=int, default=115200)
    capture.add_argument("--output", "-o", help="Output JSONL path (default: timestamped)")
    capture.add_argument("--frequency", type=float, help="CC1101 receive frequency in MHz")
    capture.add_argument("--mode", choices=["ook", "fsk"], help="Receiver modulation")
    capture.add_argument("--interactive", action="store_true", help="Send commands using stdin")
    inspect = commands.add_parser("analyze", help="Group and compare saved bursts")
    inspect.add_argument("path", help="Recorded JSONL")
    args = parser.parse_args()
    if args.command == "record":
        record(args)
    else:
        analyze(args.path)


if __name__ == "__main__":
    main()
