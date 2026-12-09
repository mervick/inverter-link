# Automatic inverter startup firmware

The `s3-autostart` and `c3-autostart` firmware builds are intended for a
battery-powered controller whose **supply is switched on by the mains-failure
detector**. No mains detection is performed in firmware.

## Startup sequence

1. On every boot, initialize the CC1101 using the board-specific SPI pins
   from `include/board_pins.h`. Wi-Fi/Bluetooth are never started.
2. Transmit the fixed `ON` code `0x5E1405` at 433.92 MHz OOK
   **20 times**, using the same pulse timing as the serial controller.
3. Wait **3,000 ms** after the first burst completes.
4. Transmit `ON` **20 more times**.
5. Put the CC1101 in hardware sleep, release the SPI bus, keep CSN HIGH,
   and put the ESP32 into deep sleep with **no timer or GPIO wake source**.

An unavailable CC1101 causes immediate deep sleep (no endless retries).
The second ON burst is attempted even if the first burst reports an error.

Deep sleep keeps the ESP32 power rail energized and does **not** physically
switch off the ESP32 or the radio module. The device remains asleep until
its power is removed and reapplied, or it is hardware-reset.

**Important:** This firmware runs the ON sequence after *any* boot/reset,
including reboot after flashing, pressing Reset/EN or a brownout. It cannot
tell whether mains power actually failed without an independent input.
Disconnect the inverter from sensitive loads while testing.

## Build and flash

For normal **ESP32-C3** operation use:

```sh
npm run build  # Compile only; does not change the connected device
npm run flash  # Compile and install; the device then sends ON automatically
```

No monitor or serial command is required after installation. The firmware stays
in flash and starts whenever power is supplied. Production serial output is
silent by default.

These shortcuts select `c3-autostart`. Plain `pio run` still defaults to
`s3-analyzer`. Explicit board-specific commands are also available:

```sh
npm run build:s3:autostart
npm run flash:s3:autostart

npm run build:c3:autostart
npm run flash:c3:autostart
```

The `npm` shortcuts expect `.venv/bin/pio` and `/dev/ttyACM0`.
For a fresh checkout, install the tooling first (`npm install` is not needed):

```sh
python3 -m venv .venv
.venv/bin/pip install platformio
.venv/bin/pip install -r tools/requirements.txt
```

If the device uses another port, specify it explicitly, for example:

```sh
.venv/bin/pio run -e c3-autostart -t upload --upload-port /dev/ttyACM1
```

Alternatively, with PlatformIO on PATH:

```sh
pio run -e s3-autostart -t upload
pio run -e c3-autostart -t upload
```

For optional JSON serial diagnostics add `-D AUTOSTART_DEBUG` to the
selected environment's `build_flags`. Debug mode waits 700 ms for the
serial connection and draws more current during startup. The production
build does not initialize serial or Wi-Fi.

## Hardware / energy

- Wire CC1101 as in `docs/wiring.md` and power it from regulated **3.3 V**.
- CC1101 CSN must remain HIGH while the ESP32 sleeps. Firmware enables
  pin hold on GPIO10 (S3) or GPIO4 (C3). A physical **10 kΩ pull-up**
  from CC1101 CSN to 3.3 V is recommended for stable sleep when the
  microcontroller is unpowered or booting.
- Battery runtime also depends on the ESP board's LEDs/LDO and DC-DC
  converter quiescent current. Deep sleep does not eliminate these loads.
- The ON frames are based on captured remote codes, but there is **no
  acknowledgement from the inverter**. Sending 40 frames does not prove
  it turned on. Independently verify the code, timing, resulting AC
  voltage and safe transfer behavior before connecting critical equipment.
- Make sure the supply has brownout protection / stable startup; rapid
  power cycling can retrigger ON transmission many times.
