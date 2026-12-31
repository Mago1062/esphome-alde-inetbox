# Alde / iNet box LIN protocol

Decoded from bus captures of an original Truma iNet box v3.1.5 on an Alde Compact 3020 HE (heater firmware R027, panel s737R300A416 EU). Raw captures are in [`logs/`](../logs/).

LIN 2.x, **9600 baud**, master = Alde panel. Temperatures are **Kelvin × 10, little-endian** (°C = value / 10 − 273.0).

## Cyclic frames (enhanced checksum)

| ID (PID) | Content |
|---|---|
| 03 (03) | bytes 0-1 target room temperature |
| 04 (C4) | bytes 0-1 hot water: 0 °C off (`AA 0A`), 50 °C normal (`9E 0C`), 65 °C boost (`34 0D`) |
| 05 (85) | byte 0 mode: `00` off, `01` gas, `02` electric, `04` gas+electric; byte 2 battery voltage × 10 |
| 06 (06) | bytes 0-1 electric power in W (`E8 03` 1 kW, `D0 07` 2 kW, `B8 0B` 3 kW) |
| 07 (47) | bytes 0-1 room temperature |
| 13 (D3) | bytes 0-1 PCB temperature |
| 15 (55) | bytes 0-1 electric power; bytes 4-5 probably mains voltage × 10 |
| 16 (D6) | heater → panel; bytes 4-5 hot water temperature |
| 18 (D8) | **published by the iNet box**: `FE FF…` idle, `FF FF…` command ready |
| 1B (5B) | bytes 0-1 heater temperature; byte 6 × 32 = burner fan RPM |

## iNet box transport (frames 3C/3D, classic checksum, iNet box NAD = 03)

- Identification: panel `7F 06 B2 00 17 46 00 1F` → iNet box `03 06 F2 17 46 00 1F 00` (supplier 0x4617 Truma, function 0x1F00).
- Software version (asked once at panel start-up): panel `03 06 B2 20 17 46 00 1F` → iNet box `03 04 F2 03 01 05` (= v3.1.5, shown in the panel Service menu).
- Periodic: `B9 00 1F 00 0x FF` → `F9 00`.
- Panel status to the iNet box: `BB 00 1F 00 LL 00 00 22 FF FF FF 54 01 <type> <type> <cnt> <chk> <data>` → `FB`.
  Types seen: `1C 51` (heater status), `02 0D` (command acknowledge, echoes the counter), `24 53` (room sensors), `0C 55`, `0C 57`, `0A 15`.
- Status `24 53` (data bytes after counter/checksum): byte 15 room sensor in use (`01` sensor 1 "Sofa", `00` sensor 2 "Bed"), byte 26 zone (`01` day, `00` night), byte 28 connected sensors as bitmask (`03` both, `02` only sensor 2), byte 19 change counter.
- The cyclic room temperature (ID 07) is always the sensor in use: the panel uses sensor 1 and falls back to sensor 2 when sensor 1 is missing or in the night zone. The temperature of the inactive sensor is not sent.
- Command: when ID 18 = `FF`, the panel sends `BA 00 1F 00 1A 00 00 22 FF FF FF`. The iNet box answers with a 37-byte multi-frame message:
  `FA 00 1F 00 1A 00 00 22 FF FF FF 54 01 10 50 <cnt> <chk> <20 data bytes>`

## Command `10 50` (20 data bytes)

| Byte | Meaning |
|---|---|
| 0 | on `01` / off `00` |
| 2-3 | target temperature (K × 10) |
| 4-5 | `FF FF` |
| 6 | hot water: `00` off, `64` normal, `C8` boost |
| 7 | electric power × 100 W: `00`, `0A`, `14`, `1E` |
| 8 | gas: `00` off, `37` on |
| 9 | heat source priority: `00` electric first, `01` gas first (also byte 9 of status `1C 51`) |
| 10-11 | `00 64` (copied from status `1C 51`) |
| 12-14 | `FF FF FF` |
| 15 | copied from byte 15 of the latest `1C 51` status |
| 16-19 | `00` |

- Counter: last acknowledged counter (`02 0D`) + 2.
- Checksum: the end-around-carry sum of all bytes from `10 50` to the end must equal `0xAA` (valid for all `54 01` messages).

