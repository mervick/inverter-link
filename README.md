# Inverter Link

ESP32-S3 / ESP32-C3 and CC1101 firmware for a custom home power station. Includes RF capture tools, a serial ON/OFF controller, and autonomous inverter startup firmware. For normal ESP32-C3 operation, use the autostart commands below.

## Components

- `s3-analyzer`, `c3-analyzer`: configurable CC1101 raw asynchronous receiver. Measures transitions on GDO0, segments pulse bursts, streams signed microsecond durations as JSON lines.
- `s3-controller`, `c3-controller`: serial-controlled transmission of captured ON/OFF frames; `toggle` is disabled.
- `s3-autostart`, `c3-autostart`: send ON automatically at boot, then enter deep sleep.
- `c3-ats-test`: USB serial bench test of the 5 V relay module on GPIO4, without wireless communication or autonomous transfer.
- `tools/rf_analyzer.py`: live console output and persistent timestamped JSONL recordings; offline capture comparison.

The captured remote uses **433.92 MHz OOK**; see [docs/protocol.md](docs/protocol.md) for the captured frames. CC1101 is not a wideband spectrum analyzer and this firmware is not a universal decoder.

## Normal operation: ESP32-C3 autostart

With the project virtual environment installed and the C3 connected over USB:

```sh
npm run build  # Build C3 autostart without flashing
npm run flash  # Build and flash C3 autostart to /dev/ttyACM0
```

After flashing, the device runs automatically on every power-on/reset: send ON
20 times, wait 3 seconds, send ON 20 more times, then sleep until a power cycle
or hardware reset. No computer, serial commands, or monitor is needed in use.
The normal build produces no serial logs. Flashing also triggers this sequence.
Mains-failure detection requires an external circuit that switches device power.
See [docs/autostart.md](docs/autostart.md) for setup and hardware details.

## ATS receiver: relay bench test (ESP32-C3)

Test only with an isolated low-voltage supply and the relay's COM/NO/NC
contacts disconnected from the ATS, mains, and inverter circuits. Verify the
relay module's 3.3 V input compatibility and polarity independently before
connecting GPIO4. Do not connect a 5 V-driven signal to an ESP32 GPIO.

Connect the new ESP32-C3 to the computer over USB and run:

```sh
npm run build:ats    # Compile the relay test
npm run flash:ats    # Flash to /dev/ttyACM0
npm run monitor:ats  # Open the serial monitor
npm run run:ats      # Flash and open the monitor
```

Send commands terminated by Enter (115200 baud):

| Command | Effect |
| --- | --- |
| `on` | Command GPIO4 active |
| `off` | Release GPIO4 (input, high impedance, no pulls) |
| `status` | Show commanded state, GPIO mode and drive level (not contact feedback) |
| `mac` | Print the Wi-Fi STA MAC without starting the radio |
| `help` | List commands |

Default polarity is active LOW, matching the confirmed relay module. At
startup and after `off`, GPIO4 is configured as INPUT (high impedance,
no internal pull-up or pull-down). No inactive voltage is actively driven.
The relay must independently turn off when its IN is disconnected.
Only `on` configures GPIO4 as OUTPUT and drives LOW. The GPIO state before
setup is not guaranteed. High impedance is not 5 V tolerance: if IN rises
above the GPIO's rated voltage when disconnected, use a suitable level
interface before connecting it. For active-HIGH modules, change
`ATS_RELAY_ACTIVE_HIGH` to 1 in the `c3-ats-test` environment. An `on` command
remains active until `off` or reset; closing the monitor does not switch it
off. No Wi-Fi, ESP-NOW, CC1101, or production transfer logic is enabled.

To read the factory MAC without replacing a firmware, connect the new board
and use `npm run mac`. This requires the PlatformIO Espressif tool package
installed by a prior build; it enters the bootloader, reads the MAC, and
leaves the chip in the bootloader without changing flash.

The existing station autostart builds and `npm run build` / `npm run flash`
remain unchanged.

## RF research setup (Ubuntu / VS Code + PlatformIO)

1. Check `docs/wiring.md` and connect CC1101 to ESP32-S3 with **3.3 V power**, SPI, and GDO0. Use the correctly rated antenna.
2. Install PlatformIO and build/upload the analyzer:

   ```sh
   pio run -e s3-analyzer -t upload
   pio device list
   ```

3. Create a Python environment and install the serial dependency:

   ```sh
   python3 -m venv .venv
   .venv/bin/pip install -r tools/requirements.txt
   .venv/bin/python tools/rf_analyzer.py record --port /dev/ttyACM0 --interactive
   ```

4. Press the inverter remote button several times. Captures appear in the terminal and are automatically saved to `captures/YYYYMMDDTHHMMSSZ.jsonl`.
5. Analyze the saved session:

   ```sh
   .venv/bin/python tools/rf_analyzer.py analyze captures/YOUR_SESSION.jsonl
   ```

Use `-e c3-analyzer` when moving to the smaller ESP32-C3, and change the wires to match `docs/wiring.md`. The compiled binaries are **not interchangeable**.

### Simple npm commands

The commands below use the project's existing `.venv`; `npm install` is not
needed. `build` and `flash` target C3 autostart. The analyzer/controller shortcuts
target ESP32-S3; upload commands use `/dev/ttyACM0`.

| Command | Effect |
| --- | --- |
| `npm run build` | Build C3 autostart |
| `npm run flash` | Build and flash C3 autostart |
| `npm run build:analyzer` | Build the S3 receiver/analyzer |
| `npm run flash:analyzer` | Flash the S3 receiver/analyzer |
| `npm run run:analyzer` | Flash the analyzer and start recording |
| `npm run capture` | Start recording without flashing |
| `npm run build:controller` | Build the S3 transmitter/controller |
| `npm run flash:controller` | Flash the S3 transmitter/controller |
| `npm run run:controller` | Flash the controller and open its console |
| `npm run monitor` | Open the controller console without flashing |
| `npm run test` | Run desktop tests |

Analyze a saved capture by passing its path after `--`:

```sh
npm run analyze -- captures/20261121T031719Z.jsonl
```

Explicit C3 commands are also available, for example:

```sh
npm run build:c3:analyzer
npm run flash:c3:controller
```

Only one firmware fits on the ESP32 at a time. `run:analyzer` installs the
receiver; `run:controller` replaces it with the transmitter.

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

## Automatic startup on power-on

Use `s3-autostart` or `c3-autostart` for the production power-failure
triggered controller. On each boot it sends **20 ON frames**, waits **3 seconds**,
sends **20 more ON frames**, then sleeps the CC1101 and enters ESP32 deep sleep
indefinitely. It never enables Wi-Fi. Plain `pio run` defaults to `s3-analyzer`,
while `npm run build` and `npm run flash` select `c3-autostart`;
flashing or resetting autostart can trigger ON even when mains power is present.

```sh
npm run build
npm run flash
# For S3: build:s3:autostart / flash:s3:autostart
```

See [docs/autostart.md](docs/autostart.md) for the sequence, safety constraints,
power use, and optional debug logging.

## Experimental controller

```sh
pio run -e s3-controller -t upload
pio device monitor -b 115200
```

Serial `status` shows CC1101 initialization status. The `toggle` command refuses
transmission because its protocol has not been captured.

The `on` and `off` commands transmit their captured, user-identified frames 20
times at 433.92 MHz OOK. Treat this as experimental until the
transmitted waveform is captured independently and the inverter response is
verified safely.

## Tests

```sh
python3 -m unittest discover -s tests -v
```

## Limitations and safety

- Build success alone does not verify RF transmission or inverter response; check wiring, CC1101 frequency variant, antenna, and USB port.
- Raw async capture is best for OOK/ASK pulse remotes. It does not automatically find carrier frequency, FSK parameters, packet synchronization, or encrypted/rolling codes.
- CC1101 `receiveDirectAsync` streams continuous demodulated data; without a true signal the GDO0 output may produce noise. Raise `min`, adjust `gap`, or isolate the remote during testing.
- RadioLib is pinned to 7.8.1 because 8.x introduces breaking API changes.
- If the inverter lacks a remote state acknowledgement, never assume a sent command would prove its actual on/off state.
- Test with no critical loads connected; observe local RF regulations and never connect ESP32 GPIO directly to high-voltage inverter circuitry.
