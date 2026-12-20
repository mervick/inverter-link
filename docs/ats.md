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
`autostart-ats` still performs its two legacy ON bursts and sleeps;
`ats` drives the configured relay OFF level and sleeps with that level held.

## Station (`autostart-ats`)

The original `autostart` mode, build and RF/sleep implementation remain
unchanged. The new build adds one step between the two 20-frame batches
(with the existing 3-second gap) and the original sleep cleanup.

1. Start the 30-second acknowledgement budget after the second batch.
2. Initialize Wi-Fi STA and ESP-NOW; wait until 5 seconds after that batch.
3. Send an encrypted ACTIVATE request; wait up to 3 seconds for its ACK.
4. If unanswered, send the same request again; wait up to 3 seconds.
5. If still unanswered, send one extra 20-frame ON burst over CC1101 and
   allow 5 seconds for inverter/receiver startup.
6. Try the same ESP-NOW request up to two more times (3 seconds each).
7. A matching application ACK ends the exchange immediately. Four unanswered
   attempts or expiration of the overall 30-second budget also end it.
   The timeout bounds waiting/retries (blocking RF/driver calls finish
   before cleanup). No endless retries.

All attempts share a random 64-bit event ID. A MAC-layer send result is
not an application ACK. Stop ESP-NOW and Wi-Fi, then execute the unchanged
CC1101 hardware sleep, SPI shutdown, CSN HIGH pin hold (GPIO4 on the
station, with the external 10 kOhm pull-up to 3.3 V), and deep sleep with no
wake sources. Bluetooth is never started.

## Receiver (`ats`)

The receiver powers on with the inverter, drives GPIO4 OUTPUT at the configured OFF level
before starting ESP-NOW and waits for an encrypted request from the configured
station. Default configuration acknowledges commands in dry-run mode and
keeps the relay output at its configured OFF level. To exercise relay output, disconnect all relay
contacts from the ATS/mains and set `ATS_RELAY_ENABLED 1` in the private
header (or pass `--enable-relay` when generating the first configuration).
Check 3.3 V input compatibility and the polarity of the entire relay
interface before connecting GPIO4. Set ATS_RELAY_ACTIVE_HIGH accordingly.

On the first valid request, when output is enabled, record the event ID in
NVS before driving the configured ON level. Issue an application ACK for the same
event (accepted request, not physical contact feedback). Keep the relay
active for **10 seconds** (`ats_config::pulseMs`) from the first accepted
request, then drive GPIO4 OFF, stop ESP-NOW/Wi-Fi and enter deep sleep
with the GPIO4 OUTPUT OFF level held and no wake sources.
During the configured event window, duplicate requests receive the same ACK but
never extend or restart the pulse. A different event is ignored until the
next power cycle. The most recent accepted event is stored so a brownout
reset does not repeat that same event. In dry-run/duplicate mode GPIO4 remains at the configured OFF level; the same configured
ACK window is used.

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

The receiver will not wake on new radio commands while in deep sleep.
It requires a power cycle/reset; if the inverter remains powered across
mains interruptions, the receiver must be power-cycled to accept a new event.
If no request arrives after boot, the receiver remains listening.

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
- `result=1`: GPIO4 was driven LOW; this is not physical contact feedback.
- `entering deep sleep`: the receiver stopped listening. Reset/power-cycle
  it before another test; even dry-run ends after the configured event window.

The debug build preserves the local relay setting and duplicate protection;
flashing it does not disable relay output if already enabled. Test with relay
contacts disconnected from ATS/mains. USB logging adds timing overhead.
Return to the normal firmware with `npm run flash:ats` after diagnosis.

### Receiver Wi-Fi scan

Only `ats-debug` performs a single synchronous scan at boot, before starting
ESP-NOW. It prints detected 2.4 GHz AP names (SSID), BSSID/MAC addresses,
channels and RSSI in dBm. Hidden names are shown as `<hidden>`; a failed
scan is logged and ESP-NOW setup still proceeds. Scan results are freed.
This is an AP inventory, not a list of every nearby device. The station uses
Wi-Fi STA/ESP-NOW without advertising an AP, so its absence is expected;
do not put a router's BSSID into the pairing configuration. ESP32-C3 does
not scan 5 GHz networks. The Arduino scan accessors have 8-bit indexes, so
output is limited to the first 256 results if the driver reports more.

With the receiver monitor open, press receiver RESET, wait for the scan to
finish and `ESP-NOW ready`, then start/reset the station using its normal
controls without connecting station USB. Requests sent during scanning can
be missed. Scanning never repeats during reception or an active relay
window, and the configured ESP-NOW channel is set after scanning.

### Station diagnostics

The optional `autostart-ats-debug` build enables existing autostart RF logs
and ATS startup/retry/ACK logs without changing pairing keys or the request
policy. `npm run run:autostart-ats-debug` flashes then monitors the station
on `/dev/ttyACM1`; `npm run monitor:station` only opens its monitor. Verify
port identity first; use explicit PlatformIO port arguments if different.
It still sends ON bursts on boot/reset, may retry ON, and enters deep sleep.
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

### Explicit relay OFF, polarity and sleep retention

`ATS_RELAY_ACTIVE_HIGH` in the private header selects polarity of the full
interface: 1 means HIGH ON / LOW OFF, 0 means LOW ON / HIGH OFF. Fallback
is 0 for existing active-low wiring. The current private setup is 1 based
on the report that HIGH energized the relay; physical verification is still
needed. `ats` and `test-ats` share the same setting; no fixed build flag
overrides it in the bench firmware.

The receiver preloads OFF before OUTPUT as the first setup action and
configures OFF before releasing previous hold. Timeout, dry run and error
paths drive OFF. Per-pin and deep-sleep GPIO hold retain that level; on
hold failure the board stays awake with OFF driven. The timer is 10000 ms.
Cold power/reset before setup and actual relay contacts cannot be verified
from source/builds. GPIO remains 3.3 V logic, not 5 V tolerant.
