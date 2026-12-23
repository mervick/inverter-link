# Optional ESP-NOW ATS request link

Both devices are ESP32-C3 SuperMini. Pair using their Wi-Fi STA MAC addresses
and shared, randomly generated PMK/LMK keys (encrypted unicast ESP-NOW,
channel 1 by default, no router or Bluetooth). The local configuration is
not tracked by git:

```sh
npm run mac                     # connect only the intended board
npm run configure:ats -- STATION_MAC ATS_MAC
```

The configuration tool refuses to overwrite existing keys. Edit
`include/ats_config.local.h` to change addresses or enable the relay while
preserving the keys; reflash both devices after changing addresses, keys or
channel. A MAC mismatch disables the link. Without configuration,
`autostart-ats` still performs its three ON bursts and sleeps;
`ats` leaves the relay GPIO as INPUT and sleeps without output hold.

## Station (`autostart-ats`)

The standalone `autostart` mode keeps its original two bursts and 3-second gap.
The paired `autostart-ats` sequence is:

1. Send 20 ON frames, wait 1 second, send 20 ON, wait 1 second, send 20 ON.
2. Immediately put CC1101 in hardware sleep, shut down SPI and hold CSN HIGH
   (GPIO4 on the station; external 10 kOhm pull-up to 3.3 V recommended).
3. Wait 1 second, initialize ESP-NOW and send ACTIVATE every 300 ms.
4. Stop on a matching application ACK or after 180 seconds from the first
   request. No additional ON bursts are sent while waiting.
5. Stop ESP-NOW/Wi-Fi and enter deep sleep without wake sources. Reset or
   power cycling is required for another station startup. Bluetooth is never started.

All requests in one exchange carry the same random event ID for matching ACKs.
A MAC-layer send result is not an application ACK. Setup failure ends the
exchange and sleeps. Blocking driver calls and debug logging can add timing overhead.

## Receiver (`ats`)

On power-up and every timer wake, GPIO4 starts as INPUT without pulls.
After ESP-NOW is ready, listen for 3 seconds. If no ACTIVATE arrives, stop
ESP-NOW/Wi-Fi and enter deep sleep with a 120-second timer, then repeat.

On ACTIVATE, drive the configured relay ON level for **10 seconds** and
immediately ACK. Keep receiving and ACK **every ACTIVATE** during this window,
using its event ID; no request extends the pulse. After 10 seconds return GPIO4
to INPUT, stop ESP-NOW/Wi-Fi and sleep for 120 seconds before listening again.
No event history is written to flash/NVS or retained in RTC memory. A request
received after the next wake can trigger another pulse, including the same
request if the station missed all earlier ACKs. This repeated pulse is allowed.

The local configuration currently enables the relay and selects HIGH
(`ATS_RELAY_ENABLED 1`, `ATS_RELAY_ACTIVE_HIGH 1`). Newly generated configurations
still default to dry-run unless explicitly enabled. Dry-run ACKs never drive
the output, but keep the same 10-second response window and 120-second sleep.
The 3-second listening window starts only after ESP-NOW initialization.
Startup errors also sleep for 120 seconds before retrying. Debug builds follow
the same cycle and do not scan nearby Wi-Fi networks.

The station's 180-second request budget covers the receiver's 120-second sleep;
activation can still take roughly two minutes if a receive window was just missed.

No acknowledgement proves actual inverter voltage, relay contact position,
or safe physical transfer. The ATS must independently enforce source
qualification and hardware break-before-make interlocking. Do not use
the ESP-NOW link as a safety interlock, nor connect the prototype to live
ATS wiring until the hardware is verified separately. GPIO4 is not
5 V tolerant. Before setup and during reset, GPIO drive is not guaranteed;
use suitable external input isolation/level interface and fail-safe bias.
For adequate radio/relay current peaks use a verified isolated 5 V supply
with margin (1 A recommended, not the old 300 mA supply unless independently
validated). Physical power remains connected while the ESP32 sleeps.

## Live ATS diagnostics

Connect the **ATS receiver** by USB, then run:

```sh
npm run run:ats-debug
```

This flashes `ats-debug` and opens the live USB log at 115200 baud. To reopen
logs without flashing: `npm run monitor:ats`. Press RESET after opening the
monitor to see startup, then restart the station with `autostart-ats`.
Only one program can use the serial port at a time. For another port, use
`.venv/bin/pio device monitor -e ats-debug --port /dev/ttyACM1 --baud 115200`.

The log shows actual/expected receiver MAC, station MAC, channel, startup
errors, received packet length/sender and rejection reason, event ID,
relay/dry-run result, ACK enqueue result, a heartbeat every 5 seconds, and
entry into deep sleep. Keys are never printed. `ACK enqueue=OK` means only
that the send API accepted the ACK, not that the station received it.
Diagnostics are queued from the Wi-Fi callback and printed in the main loop;
under heavy traffic diagnostic entries may be dropped.

- `configured self MAC mismatch`: check `ATS_RECEIVER_MAC` in
  `include/ats_config.local.h` against the receiver's actual MAC.
- `ESP-NOW ready` and `waiting for ACTIVATE`, with no `RX`: no packet reached
  the application callback. Check station startup, both MACs, matching keys
  and channel on both builds, receiver power and range. Packets rejected by
  the radio/ESP-NOW layer (including decryption failures) are not visible here.
- `unexpected sender`, `wrong length`, `invalid packet`: the callback received
  data, but the application rejected it for the logged reason.
- `result=3`: communication works in dry-run mode; relay output is disabled.
- `result=1`: GPIO4 was driven to the configured ON level (currently HIGH); this is not physical contact feedback.
- `entering deep sleep`: the receiver stopped listening. It wakes automatically
  after 120 seconds; even dry-run ends after the configured event window.

The debug build preserves the local relay setting and fixed pulse duration;
flashing it does not disable relay output if already enabled. Test with relay
contacts disconnected from ATS/mains. USB logging adds timing overhead.
Return to the normal firmware with `npm run flash:ats` after diagnosis.

### Receiver startup

No Wi-Fi AP scan is performed, including in `ats-debug`. Each wake starts
ESP-NOW directly, followed by the full 3-second receive window.

### Station diagnostics

The optional `autostart-ats-debug` build enables existing autostart RF logs
and ATS startup/retry/ACK logs without changing pairing keys or the request
policy. `npm run run:autostart-ats-debug` flashes then monitors the station
on `/dev/ttyACM1`; `npm run monitor:station` only opens its monitor. Verify
port identity first; use explicit PlatformIO port arguments if different.
It sends three ON bursts on boot/reset, sleeps CC1101, then requests every
300 ms for up to 180 seconds before deep sleep.
A CC1101 initialization failure sleeps before ESP-NOW starts; the boot
`radio_status` exposes this. `enqueue=OK` is not delivery proof. A matching
application ACK is logged separately with its result (including dry run).
No keys are printed. Start the station after the receiver is ready. If its
USB port disappears after sleep, hold BOOT and press RESET or reconnect USB,
then release BOOT to enter the bootloader before flashing.

Both debug builds queue the ESP-NOW send callback result for main-loop logs:
`TX ... MAC delivery SUCCESS/FAIL`. This is MAC-layer delivery, not application
acceptance. `TX API status=0` only means enqueue succeeded. Callbacks never
print from the Wi-Fi task; bounded diagnostic queues may drop log entries.

### Always-awake bidirectional bench firmware

`station-debug` and `ats-peer-debug` share `station-debug/` and `ats-link/`,
using Station and Receiver roles respectively. Both stay awake with USB
and encrypted ESP-NOW; neither initializes CC1101 nor drives relay GPIO.
Both use existing local pairing MACs and keys. `send` creates a fresh event
ID and transmits PROBE, which the peer replies to with PROBE_ACK. No relay
ACTIVATE is sent. Production parsers reject both diagnostic message kinds;
only builds with ATS_DEBUG_PROBE accept them. A reply only counts for the
latest nonzero event ID, preventing stale channel-test replies from passing.

Commands: `send`, `status`, `help`, `channel 1..13`. Channel changes are
volatile and must be applied to both boards. Debug peers use channel 0 to
follow the explicitly selected local channel; encryption remains enabled.
Peer readback checks registered LMK, MAC, encryption, channel and interface
without printing key values. Normal peers retain their configured channel.

Scripts target `/dev/ttyACM1` for `station-debug`, `/dev/ttyACM0` for
`ats-peer-debug`; verify identities or supply explicit PlatformIO ports.
Restore `autostart-ats` and `ats` on the correct boards after diagnosis.

### Receiver peer radio metadata

Only `ats-debug` enables a management-frame observer filtered in the callback
to the configured station source MAC. Bounded queues carry public header
metadata (destination, channel, RSSI, frame-control byte, length) to the main
loop; encrypted payloads and other devices are not copied or logged. AIR
entries indicate radio reception even if the ESP-NOW receive callback is
not invoked. Missing AIR entries are inconclusive: CRC-damaged frames may
not be delivered by the driver, and diagnostic queues may drop entries.
This adds debug overhead and is disabled in normal receiver firmware.

Peer debug `power 2..20` temporarily sets maximum transmit power in dBm.
Driver quantization is visible via `max_tx_power_quarter_dbm` (divide by 4).
This is driver configuration readback, not an RF/power-supply measurement.

### Live bench finding: station transmit-power limit (2026-12-20)

With the connected ESP32-C3 pair, both actual MACs matched configuration,
registered peers had encryption enabled and matching LMKs, and receiver to
station encrypted PROBE delivery worked. Station to receiver delivery failed
at configured maximum powers 18 and 20 dBm. Trying channels 1–13 did not
produce a complete round trip at the original high-power setting.

Changing only the station's transmit-power cap to 14 dBm restored full
bidirectional encrypted exchange. A controlled 20 → 14 → 20 → 14 dBm test
used ten requests per direction at each step: both 20 dBm steps had zero
round trips, both 14 dBm steps passed all ten per direction. Lower caps
11, 8, 5 and 2 dBm also passed the shorter two-request-per-direction check.
Receiver power remained at 20 dBm and MACs/keys were unchanged.

The station role now applies and reads back a 14 dBm limit before ESP-NOW
initialization in both production and debug firmware. Failure to apply or
verify the exact limit aborts link setup. Receiver startup power is unchanged. The observed dependency does
not identify an electrical cause: supply transients, RF hardware and PHY
calibration were not measured. CC1101 was not initialized by the bench build.

### Production rollout of the power fix

Use `autostart-ats` on the station, `ats` on the receiver, with existing local
pairing configuration. No key regeneration, channel sweep, MAC changes or
relay-setting changes are needed. Power is set through the driver after
Wi-Fi startup and before ESP-NOW init, so each reset reapplies the fix.
Plain `autostart` remains unchanged and does not use ESP-NOW.
`autostart-ats-debug` and `ats-debug` provide autonomous operation with logs
and sleep for end-to-end validation; they do not accept bench-only probes.
For the verified dual-board mapping, receiver is `/dev/ttyACM0`, station
`/dev/ttyACM1`; re-enumerate by MAC before writing firmware. Relay enablement and polarity are set by the private header. ACK DryRun
verifies communication only, not contacts or ATS transfer.

### Relay GPIO lifecycle

`ats` configures GPIO4 INPUT without pulls as the first setup operation,
then disables old per-pin and global deep-sleep hold. No driven output is
selected at startup, including on startup-error sleep paths. A fresh
accepted ACTIVATE drives the ON level for 10000 ms. Timeout returns to
INPUT before ESP-NOW/Wi-Fi shutdown and deep sleep; output hold is not used.
Dry-run requests never drive a relay output. Repeated requests within the
active window only receive ACKs; after a timer wake they may trigger a new pulse.

`ATS_RELAY_ACTIVE_HIGH` selects only the active pulse: 1=HIGH, 0=LOW. The
current private setting is 1. Idle/off is INPUT in either case. `test-ats`
shares polarity and uses INPUT at startup and on `off`. Hi-Z does not prove
physical relay contact state; behavior depends on the attached interface.
