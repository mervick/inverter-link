# Inverter Link

**English** | [Русский](README.ru.md)

ESP32-C3 SuperMini firmware for a custom power station, CC1101 inverter
remote control (433.92 MHz OOK) and an optional ESP-NOW ATS request link.

## Related project and station schematic

[JK BMS Charger Controller](https://github.com/mervick/jkbms_uart_power_station)
controls charging in the same custom power station. It runs on Arduino Pro Micro,
reads JK BMS data over UART, disconnects the charger at full charge and enables
recharge when SOC drops. Inverter Link handles inverter radio control and the
optional ESP-NOW ATS request link.

See the [power station circuit diagram](https://www.circuit-diagram.org/circuits/85978c4a61154f5b9d4b5069df222145)
for the overall station circuit and [wiring](docs/wiring.md) for this project's
ESP32-C3 and CC1101 connections.

## Firmware modes

| Mode | Function |
| --- | --- |
| `analyzer` | Capture raw CC1101 RF frames |
| `controller` | Send the captured inverter ON/OFF codes via USB serial |
| `autostart` | Original automatic inverter startup; no Wi-Fi |
| `autostart-ats` | Three ON bursts, then ESP-NOW every 300 ms for up to 180 seconds |
| `ats` | 1.5-second receive window, 10-second relay pulse, 30-second timer sleep |
| `test-ats` | Manual USB serial relay test, no wireless or automatic switching |

`npm run build` and `npm run flash` default to `autostart`
for inverter startup without ATS control. All builds target ESP32-C3; plain `pio run` selects `analyzer`.

## Setup (Ubuntu / VS Code + PlatformIO)

```sh
python3 -m venv .venv
.venv/bin/pip install platformio
.venv/bin/pip install -r tools/requirements.txt
```

The npm scripts use `.venv` and `/dev/ttyACM0`. No npm install is needed.
Each mode has `npm run build:<mode>` and `npm run flash:<mode>`. For another
USB port: `.venv/bin/pio run -e test-ats -t upload --upload-port /dev/ttyACM1`.

## Original autostart

```sh
npm run build
npm run flash
```

The unchanged sequence is 20 ON frames, 3 seconds, 20 ON frames, then
CC1101 sleep, SPI shutdown, CSN hold HIGH, ESP32 deep sleep without wake
sources. A reset/flash also triggers ON; see [autostart](docs/autostart.md)
and [wiring](docs/wiring.md) before connecting any load.

## Paired station and receiver cycle

`autostart-ats`: 20 ON → 1 s → 20 ON → 1 s → 20 ON → CC1101 sleep,
SPI off and CSN held HIGH → 1 s → ESP-NOW requests every 300 ms until ACK
or 180 seconds from the first request → Wi-Fi off and deep sleep without a timer.

`ats`: GPIO4 INPUT without pulls → ESP-NOW ready → listen for 1.5 seconds.
Without a request, sleep for 30 seconds and repeat. On ACTIVATE, drive the
configured level (currently HIGH) for 10 seconds and ACK every request during
the pulse without extending it; release GPIO4 to INPUT and sleep for 30 seconds.
No request history is saved to flash or RTC; another pulse after waking is allowed.
Bluetooth is never started. See [ATS details](docs/ats.md).

## ATS test and ESP-NOW configuration

```sh
npm run run:test-ats
```

Manual commands (115200 baud): `on`, `off`, `status`, `mac`, `help`.
GPIO4 starts as INPUT with no pulls. `on` drives the level selected by
`ATS_RELAY_ACTIVE_HIGH` in `include/ats_config.local.h`; `off` returns to INPUT. The `on` command remains active until `off` or reset;
closing the monitor does not turn it off. For an active-HIGH bench module,
change `ATS_RELAY_ACTIVE_HIGH` in `test-ats`. There is no physical contact
feedback. Disconnect relay contacts from the ATS and all high-voltage
sources during testing.

Read the factory Wi-Fi STA MAC without reflashing using `npm run mac` (the
PlatformIO esptool package must have been installed by a previous build).
It enters the bootloader and leaves the chip there without changing flash.

Use both MACs to configure an encrypted pairing locally:

Connect each board separately and run `npm run mac` to read its Wi-Fi STA
MAC. Enter the addresses directly in the command below: replace
`STATION_MAC` with the station board's MAC (`autostart-ats`, with CC1101),
and `ATS_MAC` with the ATS receiver board's MAC (`ats`, with the relay).
The station address comes first, the receiver address second.

```sh
npm run configure:ats -- STATION_MAC ATS_MAC
npm run flash:ats               # receiver, connected by USB
npm run flash:autostart-ats     # station, connected by USB
```

For example (replace these sample addresses with your own):

```sh
npm run configure:ats -- AA:BB:CC:DD:EE:01 AA:BB:CC:DD:EE:02
```

The command writes the addresses to `include/ats_config.local.h`:
`ATS_STATION_MAC` is the station and `ATS_RECEIVER_MAC` is the ATS receiver.
If this file already exists, edit those fields there, preserving the keys;
the configuration command will refuse to overwrite it. Reflash both boards
after changing the addresses.

The generated private header is gitignored; both devices must use the same
configuration. Default is a communication-only dry run. For disconnected
low-voltage relay testing, enable the output explicitly in the local header
(`ATS_RELAY_ENABLED 1`) and reflash the receiver. See
[the ATS workflow and limitations](docs/ats.md) for details.

## RF research

```sh
npm run run:analyzer
npm run capture        # record without reflashing
npm run run:controller
npm run monitor        # serial console without reflashing
npm run analyze -- captures/YOUR_SESSION.jsonl
npm run test
```

Captures are automatically saved to `captures/YYYYMMDDTHHMMSSZ.jsonl`.
Only one firmware runs on a device at a time.

### Serial receiver commands

Send commands through `--interactive` (stdin) or via `pio device monitor -b 115200` (not both at once). Each command ends with Enter.

| Command | Effect |
| --- | --- |
| `status` | Current receiver parameters |
| `help` | List commands |
| `freq 433.92` | Tune receiver to 433.92 MHz |
| `freq 868.35` | Alternative band; requires compatible antenna/module |
| `mode ook` | OOK / ASK demodulation (default) |
| `mode fsk` | 2-FSK demodulation |
| `bw 270` | Change receive bandwidth (kHz; CC1101 supported values) |
| `gap 12000` | Burst delimiter: silence at least 12,000 microseconds |
| `min 16` | Minimum captured transitions to report |

Start with `433.92`/OOK, try other *supported* channels and modulation if no bursts are captured. These commands tune reception only; they do not transmit. An empty log does **not** prove the remote has no RF signal.

### Raw log format

Each UART line is JSON. The desktop logger adds a UTC `captured_at` timestamp and saves **all** events including errors. Example (illustrative, not from your remote):

```json
{"type":"capture","uptime_ms":15423,"frequency_mhz":433.92,"modulation":"ook","truncated":false,"pulses_us":[350,-700,350,-350,700]}
```

Positive `pulses_us` are GDO0 high durations; negative are GDO0 low durations, in microseconds. Captures contain **demodulated GPIO activity**, not exact RF waveforms or verified on/off commands. The first/last edge may be incomplete. Short captures are filtered out by `min`; long ones may be split with `truncated=true`. A log `overflow` event means data loss during capture.

`analyze` clusters bursts by a rough timing similarity heuristic; rolling codes, dynamic fields, inverted polarity, other modulations, and protocol framing require deeper investigation.

### Experimental controller

Serial `status` shows CC1101 initialization status. `on` and `off` transmit
the captured codes 20 times at 433.92 MHz OOK; `toggle` is deliberately
disabled because its protocol has not been captured. Verify the response
independently. See [RF protocol](docs/protocol.md).

## Limitations

- RadioLib is pinned to 7.8.1; 8.x introduces breaking API changes.
- RF transmission and ESP-NOW ACKs do not confirm inverter output or actual
  ATS position. Only the ATS's independent hardware interlock and source
  monitoring can establish that transfer is safe.
- Bench-test with isolated low-voltage supplies, no live relay contacts,
  and no critical inverter loads. Never connect an ESP32 GPIO to mains or 5 V logic.

## Live ATS logs

Connect the ATS receiver by USB and run `npm run run:ats-debug` to flash the
diagnostic firmware and open live logs. Use `npm run monitor:ats` to reopen
the monitor without flashing. Press RESET with the monitor open, then restart
the station. See [diagnostic steps and log meanings](docs/ats.md#live-ats-diagnostics).

Neither receiver build scans nearby Wi-Fi networks. After `ESP-NOW ready`,
the receiver listens for 1.5 seconds, then sleeps for 30 seconds if no request
arrives. An accepted request starts the 10-second relay/ACK window before sleep.

### Station USB diagnostics

For a station on `/dev/ttyACM1`, `npm run run:autostart-ats-debug` flashes
and monitors the diagnostic station build; `npm run monitor:station` reopens
logs. This reports CC1101 initialization/bursts, ESP-NOW startup, MAC/channel,
ACTIVATE attempts and matching ACK results. It still sends inverter ON at
boot/reset and sleeps afterwards. Keys are unchanged and never logged.
Wait for receiver `ESP-NOW ready` before starting the station. If its USB
port disappears in sleep, hold BOOT, press RESET (or reconnect USB), then
release BOOT to enter the bootloader. For another port use explicit
`--upload-port`/`--port` with PlatformIO. Normal `autostart-ats` remains quiet.

Debug logs include `TX ... MAC delivery SUCCESS/FAIL` from the send callback.
MAC delivery success does not prove application processing; only a matching
ACK does. `TX API status=0` means the send API accepted the packet.

### Always-awake bidirectional ESP-NOW diagnostics

Flash `station-debug` on the station (`npm run run:station-debug`, default
`/dev/ttyACM1`) and `ats-peer-debug` on the ATS board
(`npm run run:ats-peer-debug`, default `/dev/ttyACM0`). Verify ports first.
Both preserve pairing MACs/keys and keep USB/ESP-NOW active; neither controls
CC1101 or the relay. `send` sends a fresh diagnostic PROBE, and the peer
automatically returns PROBE_ACK. Normal firmware rejects these message kinds.

Serial commands: `send`, `status`, `help`, `channel 1` through `channel 13`.
Set the same channel on both boards, then test sending from each direction.
Channel changes are volatile and reset to the local configuration on reboot.
`MAC delivery SUCCESS` proves MAC delivery; `matching PROBE_ACK received`
proves the round trip. Startup `peer readback` checks driver encryption,
LMK equality and MAC equality without printing keys. Continuous Wi-Fi uses
power. Restore `autostart-ats`/`ats` on the correct ports after diagnosis;
normal station firmware sends ON at boot and normal builds sleep again.

Receiver `ats-debug` also logs `AIR peer header`: management-frame metadata
from the configured station MAC only (destination, channel, RSSI). Payloads
are not logged. AIR without RX means the radio heard a peer frame that did
not reach the ESP-NOW callback; no AIR is not proof of no transmission,
since damaged frames and overflowing diagnostic queues may be omitted.

Always-awake peer debug builds also accept `power 2` through `power 20`
(dBm). Changes are volatile and the driver quantizes requested values.
`max_tx_power_quarter_dbm` reports the driver setting in quarter-dBm units,
not a measurement of radiated power or board supply quality.

On the tested pair, station power caps of 18–20 dBm reproduced one-way
loss; 14 dBm restored encrypted round trips in both directions. A repeated
20 → 14 → 20 → 14 dBm test reproduced failure/recovery. All station ESP-NOW modes, including production `autostart-ats`,
now apply and verify a 14 dBm limit before ESP-NOW starts.
The underlying electrical/RF cause was not measured. See the
[live bench findings](docs/ats.md#live-bench-finding-station-transmit-power-limit-2026-12-20).

### Working firmware after ESP-NOW diagnosis

The fix is built into firmware; keep the existing local MACs, keys and
channel. Station role applies and reads back a 14 dBm Wi-Fi power cap before
starting ESP-NOW; failure aborts link setup. Receiver power is unchanged.
Flash `autostart-ats` on the station and `ats` on the receiver. With the
current two-board USB mapping:

```sh
.venv/bin/pio run -e ats -t upload --upload-port /dev/ttyACM0
.venv/bin/pio run -e autostart-ats -t upload --upload-port /dev/ttyACM1
```

Verify MAC/port identities first. The default `npm run flash` still installs
legacy `autostart` without ESP-NOW. `autostart-ats-debug`/`ats-debug` run the
same autonomous workflow with USB diagnostics; unlike peer debug builds,
they execute the station ON sequence and receiver event window/deep sleep.
The current private relay setting is preserved; `ATS_RELAY_ENABLED 0` means
communication-only dry run, not actual relay actuation.

### Relay activation and idle input

The receiver starts with GPIO4 as INPUT, with no internal pulls or driven
level, and releases any old pad/deep-sleep output hold. Only an
ACTIVATE can enable OUTPUT. `ATS_RELAY_ACTIVE_HIGH 1` selects HIGH for the
10-second pulse; 0 selects LOW. The current local setting is 1.

After the configured pulse, GPIO4 returns to INPUT and the receiver sleeps;
no output level is held. Dry-run and startup-error paths leave
GPIO4 as INPUT. `test-ats` uses the same polarity, starts in INPUT and
returns to INPUT on `off`. Hi-Z describes the GPIO, not physical relay
contact state; idle behavior depends on the connected interface.
