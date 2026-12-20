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
`ats` releases the relay GPIO and sleeps.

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

The receiver powers on with the inverter, releases GPIO4 (Hi-Z / INPUT,
no pulls), starts ESP-NOW and waits for an encrypted request from the configured
station. Default configuration acknowledges commands in dry-run mode and
does not drive the relay. To exercise relay output, disconnect all relay
contacts from the ATS/mains and set `ATS_RELAY_ENABLED 1` in the private
header (or pass `--enable-relay` when generating the first configuration).
Check the relay's 3.3 V compatibility, active-low polarity, and safe
disconnected-IN behavior before connecting GPIO4.

On the first valid request, when output is enabled, record the event ID in
NVS before asserting GPIO4 LOW. Issue an application ACK for the same
event (accepted request, not physical contact feedback). Keep the relay
active for **30 seconds** from the first accepted request, then release GPIO4
to Hi-Z, stop ESP-NOW/Wi-Fi and enter deep sleep with no wake sources.
During the 30-second window, duplicate requests receive the same ACK but
never extend or restart the pulse. A different event is ignored until the
next power cycle. The most recent accepted event is stored so a brownout
reset does not repeat that same event. In dry-run/duplicate mode no GPIO
output is driven; the same 30-second ACK window is used.

No acknowledgement proves actual inverter voltage, relay contact position,
or safe physical transfer. The ATS must independently enforce source
qualification and hardware break-before-make interlocking. Do not use
the ESP-NOW link as a safety interlock, nor connect the prototype to live
ATS wiring until the hardware is verified separately. A Hi-Z pin is not
5 V tolerant. Before setup and during reset, GPIO drive is not guaranteed;
use suitable external input isolation/level interface and fail-safe bias.
For adequate radio/relay current peaks use a verified isolated 5 V supply
with margin (1 A recommended, not the old 300 mA supply unless independently
validated). Physical power remains connected while the ESP32 sleeps.

The receiver will not wake on new radio commands while in deep sleep.
It requires a power cycle/reset; if the inverter remains powered across
mains interruptions, the receiver must be power-cycled to accept a new event.
If no request arrives after boot, the receiver remains listening.
