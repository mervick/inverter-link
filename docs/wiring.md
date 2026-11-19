# Hardware wiring and power

This guide covers the ESP32-S3 dual-USB-C development board in the project photos, the optional ESP32-C3 SuperMini, and the **CC1101** sub-GHz radio module with an external antenna.

> **Before wiring:** Disconnect **all** power. Check the actual silkscreen markings on both boards and verify the pinout with the seller's documentation if any label is unclear. The CC1101 breakout in the photo has a 2x4 connector, but the visible photo is **not sufficient to establish its physical pin order**. Never wire by position alone.

## 1. CC1101 to ESP32-S3 / ESP32-C3

These are **GPIO numbers** (the numbers printed on the ESP32 board), not physical header-position indices.

| CC1101 marking | ESP32-S3 dual USB-C | ESP32-C3 SuperMini | Purpose |
| --- | --- | --- | --- |
| VCC / VDD / 3.3V | **3V3** | **3V3** | Regulated 3.3 V supply |
| GND | **GND** | **GND** | Common ground |
| SCK / SCLK | **GPIO12** | **GPIO5** | SPI clock |
| MISO / SO | **GPIO13** | **GPIO7** | Radio → ESP32 |
| MOSI / SI | **GPIO11** | **GPIO6** | ESP32 → radio |
| CSN / CS / SS | **GPIO10** | **GPIO4** | SPI chip select |
| GDO0 / GD0 | **GPIO9** | **GPIO3** | Demodulated pulse input |
| GDO2 / GD2 | Not connected | Not connected | Not used by current firmware |

The S3 photographed board has labels 9, 10, 11, 12, 13 near the lower portion of the left header when both USB connectors point downward. Find **3V3** and **GND** by their printed labels; do not substitute **5Vin** for **3V3**.

The pins are configured in [`include/board_pins.h`](../include/board_pins.h). Any wiring changes must match that file.

**Signal levels:** ESP32 GPIO and CC1101 SPI lines are 3.3 V logic; no 5 V level-shifting is needed between these boards. Never connect the CC1101 to 5 V or an ESP32 GPIO to higher voltage.

**Antenna:** Fit the external antenna intended for this CC1101 module's actual tuned RF band. The presence of an antenna does not prove that this specific module is tuned for 433 MHz. Confirm the module variant before testing other frequency bands.

## 2. Power distribution

Use **one power input to the ESP32**, and power CC1101 from the ESP32's regulated **3V3** pin (provided the development board's regulator can deliver enough current).

```text
                 ESP32-S3 (or ESP32-C3)
                  +-----------------+
  5 V input ----->| USB-C or 5Vin   |
                  |                 |
                  | 3V3 o-----------+----> CC1101 VCC (3.3 V only)
                  | GND o-----------+----> CC1101 GND
                  | GPIOs ----------+----> CC1101 SPI + GDO0
                  +-----------------+
```

Choose **exactly one** of these supply modes:

### A. Development and debugging: computer USB-C (recommended)

1. Wire the CC1101 per the table above while USB is unplugged.
2. Connect ESP32-S3 to your computer via a **data-capable** USB-C cable.
3. The ESP32's on-board regulator supplies 3.3 V to CC1101.
4. Upload the analyzer and read logs through the serial port.
5. Two-USB-C clones may use one connector for native USB and another for USB-UART. Test which port enumerates on your PC; do not connect both simultaneously unless the board's specific schematic permits it.

No separate CC1101 supply is required in this mode.

### B. Standalone: external USB-C 5 V adapter (simplest)

1. Disconnect the ESP32 from the computer.
2. Connect a regulated 5 V USB power adapter (suggested capacity **at least 1 A**, preferably 2 A) to one ESP32 USB-C port.
3. Leave CC1101 connected to ESP32 **3V3** and **GND** as before.
4. The firmware starts automatically at power-up. The present controller firmware **does not yet operate the inverter**, and USB serial logs are not remotely available.

### C. Installed in the power station: regulated external 5 V to 5Vin

Only do this after **identifying and verifying the actual `5Vin` / `5V` input** on your exact development board, including whether it is rated for external supply. The photographed S3 board appears to expose a `5Vin` marking near the bottom-left header; confirm on the physical board.

```text
STATION BATTERY DC SIDE
  12 / 24 / 48 V nominal (actual range must be checked)
                |
      appropriately rated DC fuse
                |
      protected DC-DC step-down converter
      input: full battery voltage range
      output: regulated 5.0 V, >= 1 A (2 A recommended)
                |
                +---- +5 V ----> ESP32 5Vin (only if verified)
                |
                +---- GND -----> ESP32 GND

ESP32 3V3 -------------------> CC1101 VCC
ESP32 GND -------------------> CC1101 GND
ESP32 GPIOs -----------------> CC1101 SPI/GDO0
```

- **Never** feed raw battery voltage (12 V, 24 V, 48 V, etc.) into ESP32 `5Vin` or `3V3`.
- Do not connect this circuit to the inverter's 230 V AC output or any mains/high-voltage terminals.
- Use an appropriately protected/fused DC-DC converter, secure insulated connections, and keep the low-voltage board physically segregated from high-voltage circuitry. If battery/ground isolation is uncertain, seek an appropriately isolated DC-DC design.
- Use a multimeter to confirm the output voltage **and polarity** before connecting ESP32; a nominally 5 V source is not proof of correct wiring.
- In this mode, **unplug the USB cable from the PC before feeding 5 V to 5Vin**. Do not simultaneously supply 5 V from the USB connector and an external 5Vin source unless the board manufacturer's schematic specifically confirms safe power-path isolation.
- Leave the CC1101 powered from the ESP32's **3V3** output; you do **not** need to disconnect and independently power the CC1101 when switching ESP32 power sources.

### D. External regulated 3.3 V (advanced, not the default)

On compatible ESP32 boards, an **accurate, stable 3.3 V** supply may be fed through `3V3` with GND after checking the exact board schematic and regulator reverse-current behavior. This bypasses parts of the normal 5 V power path; incorrect wiring may damage the ESP32. Do **not** use this as the first-power-up method, or simultaneously power USB/5Vin without a verified isolation design.

## 3. Safe switch from PC debugging to power-station supply

1. Finish the receive-only test, save the JSONL file on your PC, and stop the serial logger.
2. Unplug USB from the ESP32, and switch off/disconnect the external power source.
3. Verify the DC-DC output with a multimeter (5.0 V DC and correct polarity).
4. Connect converter **+5 V → verified ESP32 5Vin**, converter **GND → ESP32 GND**.
5. Leave the CC1101-to-ESP32 wiring exactly as in section 1.
6. Apply power and verify normal ESP32 startup. If needed, switch back to USB **only after disconnecting external 5Vin**.

## 4. First-power checklist

- [ ] The board has no power while wires are installed or moved.
- [ ] CC1101 **VCC** really connects to ESP32 **3V3**, never 5Vin.
- [ ] CC1101 **GND** and ESP32 **GND** are connected.
- [ ] All SPI/GDO0 labels correspond to the table, with no shorted adjacent contacts.
- [ ] The correct RF antenna is attached.
- [ ] Exactly one verified supply path is active.
- [ ] The firmware reports a successful CC1101 initialization; then test the receiver.

## 5. Important limitations

- CC1101 does not automatically identify a radio remote's carrier frequency or protocol. The analyzer starts at a **hypothetical** 433.92 MHz OOK mode.
- The current analyzer is receive-only; its logs are created **on the computer** while USB serial is connected.
- The current controller is deliberately non-transmitting. There is no verified inverter on/off command, feedback mechanism, or web control yet.
- Do not assume that a hypothetical RF transmit command guarantees the inverter's actual power state.
