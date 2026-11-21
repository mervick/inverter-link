# Inverter remote protocol research

## Confirmed captures

### ON command

- User-confirmed button: `ON`
- Capture date: 2026-11-21
- Source capture: `captures/20261121T031719Z.jsonl`
- Receiver settings: 433.92 MHz, OOK
- Captured bursts: 70
- Dominant frame: 49 transitions, approximately 39.4 ms
- Dominant group repetitions: 53
- No dominant frame was marked as truncated

The dominant frame uses two pulse widths:

- short: approximately 400 microseconds
- long: approximately 1,220 microseconds

Treating each HIGH/LOW pair as one symbol gives 24 symbols plus a final trailing
HIGH pulse:

- `short HIGH, long LOW` -> `0`
- `long HIGH, short LOW` -> `1`

Under that convention, the observed ON payload is:

```text
010111100001010000000101
```

Hexadecimal representation: `0x5E1405`.

Representative raw frame, in signed microseconds (positive is GDO0 HIGH,
negative is GDO0 LOW):

```text
[417, -1237, 1197, -432, 381, -1235, 1210, -426,
 1210, -426, 1210, -401, 1234, -401, 401, -1234,
 375, -1234, 400, -1221, 405, -1229, 1219, -407,
 380, -1236, 1211, -409, 403, -1223, 400, -1236,
 384, -1218, 390, -1244, 379, -1237, 377, -1221,
 400, -1234, 1197, -430, 395, -1222, 1218, -408,
 408]
```

The bit convention may be logically inverted by the transmitter or receiver.
The raw timings above are the authoritative observation. Capture and compare the
OFF command before implementing transmission, and verify whether the payload is
fixed across multiple power cycles and button presses.

## Experimental ON transmission

The `s3-controller` and `c3-controller` firmware expose the serial command
`on`. It transmits the observed ON payload 20 times at 433.92 MHz OOK,
using 400 microsecond short pulses, 1,225 microsecond long pulses, and a 12,300
microsecond gap between frames. The `toggle` command remains disabled until its
protocol is captured.

### OFF command

- User-confirmed button: `OFF`
- Capture date: 2026-11-21
- Source capture: `captures/20261121T033048Z.jsonl`
- Receiver settings: 433.92 MHz, OOK
- Captured bursts: 117
- Clean identical frames: 103
- Dominant frame: 49 transitions, approximately 39.5 ms
- Payload: `010111100001010000001011`
- Hexadecimal representation: `0x5E140B`

The controller's `off` command transmits this payload 20 times using the same
pulse timing and frame gap as `on`. The `toggle` command remains disabled.
