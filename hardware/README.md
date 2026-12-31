# Hardware

## PCB Ver 1.2

ESP32 MiniKit + TJA1021 LIN transceiver + 5 V buck converter. 114 × 70 mm, 2 layers, SMD parts on the top side (1206, SMA/SMB and SO8, suitable for hand soldering), all connectors on one edge. Built, bench-tested with a LIN analyzer as bus master, then installed in a motorhome in December 2026.

| File | Content |
|---|---|
| [`gerber-v1.2.zip`](pcb-v1.2/gerber-v1.2.zip) | Gerber and drill files, as used for production |
| [`alde-inetbox.sch`](pcb-v1.2/alde-inetbox.sch), [`.brd`](pcb-v1.2/alde-inetbox.brd) | Schematic and board, EAGLE format (Fusion Electronics) |
| [`alde-inetbox-lib.lbr`](pcb-v1.2/alde-inetbox-lib.lbr) | Library with the project's own parts |

![PCB layout](../docs/images/pcb-layout.png)

### Schematic overview

```
 12V ─ J1 ─ F1 ─ D1 ─┬─ D2 (TVS) ─ C1 / C2 ─ U1 buck 5V ─ D3 ─ +5V ─ MiniKit VCC (C3)
                     └─ U4 VBAT (C4) ; R5 10k ─ U4 WAKE_N       MiniKit 3V3 ─ +3.3V
 MiniKit IO17 ── R4 100R ── U4 TXD
 MiniKit IO16 ── R1 100R ─┬─ U4 RXD (open drain)
                          └─ R2 10k ── +3.3V
 +3.3V ── U4 SLP_N        U4 INH not connected (slave)
 U4 LIN ─┬─ C5 220pF ── GND
         └─ J2.3 ═ J3.3
 GND ── J2.5 ═ J3.5 ;  J2.2 ═ J3.2 and J2.4 ═ J3.4 are only passed through
 MiniKit IO25 ── J5 (flow sensor) ;  MiniKit IO4 ── J4 (DS18B20, pull-up R3)
```

### Bill of materials

| Ref. | Value | Package |
|---|---|---|
| U4 | TJA1021T/20 LIN transceiver | SO8 |
| U1 | Mini buck converter module, fixed 5 V output, 5–28 V input | module, holes 14.7 × 8.6 mm apart |
| U2 | ESP32 MiniKit (ESP32-WROOM-32) | 4 × 10 pins |
| R1, R4 | 100 Ω | 1206 |
| R2, R5 | 10 kΩ | 1206 |
| R3 (only for J4) | 4.7 kΩ | 1206 |
| C1, C4 | 100 nF 50 V X7R | 1206 |
| C2 | 10 µF 35 V or 50 V X5R/X7R | 1206 |
| C3 | 22 µF 16 V X5R | 1206 |
| C5 | 220 pF 50 V C0G | 1206 |
| D1 | SS34 | SMA (not SMC) |
| D2 | SMBJ18A | SMB |
| D3 | SS14 | SMA |
| F1 | Würth 696106003002 + 5×20 mm fuse, 500 mA slow | THT |
| J1 | Würth 691322110002 (12 V input) | THT |
| J4 (optional), J5 (optional) | Würth 691322110003 | THT |
| J2, J3 | Würth 615006138421 (RJ12) | THT |

All capacitors are ceramic and have no polarity, even where the schematic shows a "+". For the diodes, the band on the body is the cathode.

### Wiring

- **J1**: 12 V from the vehicle, + and GND as printed on the board.
- **J2 or J3**: heater TIN socket (X8A, black) with a **straight** RJ12 cable. The two sockets are in parallel.
  The contact numbers in the schematic (LIN = 3, GND = 5) count from the opposite side to the cable table in the main README (LIN = 4, GND = 2). It is the same wiring.
- **J4 "temp"**: DS18B20, + (3.3 V) / S / GND. **J5 "flow"**: flow sensor, + (3.3 V) / S / GND.

Before the first connection to the heater, with everything switched off, check the cable with a multimeter: the black wire must reach GND of J1 and the green wire pin 6 (LIN) of U4. The yellow wire must not be connected to GND: on the PANEL socket it carries 12 V.

## Enclosure

3D-printed box with a screw-on lid. The box has 4 supports for the board and 2 mounting flanges.

| File | Content |
|---|---|
| [`box.3mf`](enclosure/box.3mf) | Box, ready to slice |
| [`lid.stl`](enclosure/lid.stl), [`lid.step`](enclosure/lid.step) | Lid (75 × 130 × 5 mm) |
| [`enclosure.f3d`](enclosure/enclosure.f3d) | Editable Fusion model |

![Open box](../docs/images/box-open.jpg)
