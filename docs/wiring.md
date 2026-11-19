# CC1101 wiring

**Important:** verify your exact board pinout and the labels on your CC1101 breakout before applying power. The photographed ESP32-S3 appears to expose the GPIO pins listed here, but clone boards and CC1101 breakout orientations differ. Do **not** infer CC1101 pin order solely from a product photo.

| CC1101 pin | ESP32-S3 GPIO | ESP32-C3 SuperMini GPIO |
| --- | ---: | ---: |
| VCC | 3V3 | 3V3 |
| GND | GND | GND |
| SCK / SCLK | 12 | 5 |
| MISO / SO | 13 | 7 |
| MOSI / SI | 11 | 6 |
| CSN / CS | 10 | 4 |
| GDO0 | 9 | 3 |
| GDO2 | Not connected | Not connected |

- **CC1101 is a 3.3 V device**. Do not connect VCC to 5 V.
- ESP32 and CC1101 must share ground.
- Attach the antenna intended for the module's operating band.
- USB supplies power to the ESP32; its 3V3 regulator may power the CC1101 if rated for the combined load.
- Do not power the board from external 5 V and USB simultaneously unless your particular board has documented power-path isolation.
- Never wire any of these pins directly to inverter mains, high-voltage terminals, or power-switch contacts.
- The second USB-C connector on an ESP32-S3 board may be USB-UART rather than native USB; test the port exposed to your OS.
- GPIO choices are defined in `include/board_pins.h` and may be changed together with physical wiring.
