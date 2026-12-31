# ESPHome Alde iNet box

*[Versione italiana](README.it.md)*

Control and monitor an **Alde Compact 3020 HE** heater from Home Assistant, with an ESP32 that takes the place of the **Truma iNet box** on the heater's LIN (TIN) bus. This repository contains the ESPHome component, the PCB, the 3D-printed enclosure and the decoded protocol.

| ![Assembled board](docs/images/board.jpg) | ![Closed box](docs/images/box-closed.jpg) |
|---|---|

The iNet-ready Alde panel uses the same transport as a Truma CP Plus, but with **Alde-specific message types**. This project implements those messages, decoded from captures of an original iNet box.

## Status

Working on the system below, in both directions (Home Assistant → panel and panel → Home Assistant). An earlier prototype ran for more than 16 hours without disconnections. Other panel and heater versions are untested: please open an issue with your results.

| Tested with | |
|---|---|
| Heater | Alde Compact 3020 HE (2017), firmware R027 |
| Panel | Alde 3020 HE **iNet-ready**, software s737R300A416 EU, panel PCB rev. 1699 |
| Original iNet box | Truma iNet box v3.1.5 |
| ESPHome | 2026.11 on the heater, ESP-IDF framework, ESP32-WROOM-32 |

> **You need an iNet-ready panel.** The panel is the bus master and applies the commands to the heater. With other panels commands will not work, and reading values is untested.

## Safety

- This is a gas appliance. Keep the original Alde panel installed and working. You use this project at your own risk.
- **Never connect the original iNet box and the emulated one at the same time.**
- The yellow wire on the heater's PANEL socket carries 12 V. Never connect it to ground.

## Contents

| Path | Content |
|---|---|
| [`components/alde_inetbox/`](components/alde_inetbox/) | ESPHome external component |
| [`alde-inetbox.yaml`](alde-inetbox.yaml) | Example configuration with all heater entities |
| [`alde-inetbox-pcb.yaml`](alde-inetbox-pcb.yaml) | The same, plus the PCB's flow and temperature sensors |
| [`alde-monitor.yaml`](alde-monitor.yaml) | Listen-only bus monitor, for reverse engineering |
| [`hardware/`](hardware/README.md) | PCB Ver 1.2, bill of materials, wiring, enclosure |
| [`docs/protocol.md`](docs/protocol.md) | LIN protocol |
| [`logs/`](logs/README.md) | Bus captures |

## Hardware

Use the [PCB in this repository](hardware/README.md), or build your own with:

- an ESP32 (UART2: TX GPIO17, RX GPIO16);
- a LIN transceiver such as the TJA1021, in **slave configuration, without the 1 kΩ master pull-up** (on a "LINTTL3" module do **not** bridge INH and LIN), with SLP held high;
- a 12 V supply from the vehicle, because the heater's TIN socket does not provide it, with its ground in common with the bus.

### Where to connect

Plug into the heater's **TIN socket (X8A, black RJ12)**, i.e. where the iNet box would be connected. On the heater PCB the PANEL (X8, red) and TIN (X8A) sockets are on the same LIN bus. The TIN sockets of the iNet box are also wired in parallel.

Note: the Alde manual shows panel rev. 1445 (sockets "Heater" and "TIN Bus"). Panel rev. 1699 has "CI Bus" (yellow, top) and "Heater" (red, bottom). The label inside your panel cover is the reference.

### Heater cables (RJ12 6P4C)

Viewed from the top, latch down, pins counted from the right. Both heater sockets share LIN and GND, but **only the PANEL socket carries 12 V** (it powers the panel, which has no supply of its own). Voltages measured against black (GND) with the system powered:

| Pin | Colour | Signal | TIN socket (X8A, iNet box) | PANEL socket (X8, panel) |
|---|---|---|---|---|
| 1 | – | not connected | – | – |
| 2 | black | GND | 0 V | 0 V |
| 3 | red | unknown | ~0.8 V (no supply) | not measured |
| 4 | green | **LIN** | LIN | LIN |
| 5 | yellow | **+12 V** (panel supply) | ~0.8 V (no supply) | **12 V** |
| 6 | – | not connected | – | – |

![RJ12 plug with LIN and GND marked](docs/images/rj12-pinout.jpg)

*LIN and GND on the RJ12 plug. The photo shows the contact side, with the latch behind and the cable at the top. Counted from the left, GND is contact 2 and LIN is contact 4, as in the table; counted from the right they are 5 and 3, the numbers used in the PCB schematic. Photo: [inetbox.py](https://github.com/danielfett/inetbox.py/blob/master/docs/pinout.jpg) by Daniel Fett, GPL-3.0.*

The ~0.8 V on red/yellow at the TIN socket is a floating/leakage reading, not a usable supply. Use only GND and LIN. If you build a pass-through board with two RJ12 sockets, route pins 3 and 5 straight through without connecting them to anything: plugged into the PANEL socket, pin 5 carries 12 V.

## Installation

1. Copy this repository's YAML files and the `components` folder to your ESPHome folder (`/config/esphome` in Home Assistant).
2. Add the entries of [`secrets.yaml.example`](secrets.yaml.example) to your `secrets.yaml`.
3. **First run with `emulate_inetbox: false`** (listen only). The original iNet box can stay connected. Check that the values match the panel.
4. **Disconnect the original iNet box**, then set `emulate_inetbox: true` and flash again. For every change made in Home Assistant the log shows `Sending command: …` followed by `Panel acknowledged command 0x..`.

> **Do not change settings in Home Assistant before the ESP32 has received data from the panel.** A command queued without that data starts from default values (20 °C, gas, electric and hot water off) and is sent as soon as the panel connects. A restart of the ESP32 clears it.

Minimal configuration:

```yaml
external_components:
  - source:
      type: local
      path: components
    components: [alde_inetbox]

alde_inetbox:
  id: alde
  tx_pin: 17
  rx_pin: 16
  uart_num: 2              # optional, default 2
  emulate_inetbox: false   # true = act as the iNet box

climate:
  - platform: alde_inetbox
    name: "Heating"
```

### Entities in the example

- **Climate "Heating"**: current room temperature, target 5–30 °C (0.5 steps). HEAT restores the last heat source used (otherwise gas); OFF switches gas and electric off.
  - **Presets** = heat source: Gas, Electric 1/2/3 kW, Gas + 1/2/3 kW
  - **Fan modes** = hot water: Hot water off / normal / boost (HA climate has no hot water field, so the fan mode slot is used)
  - All of these can be added to a dashboard card from the HA UI editor (card features "Climate HVAC modes", "Climate preset modes", "Climate fan modes"), so the separate entities below are optional.
  - Requires a recent ESPHome (custom presets and fan modes use the climate API of ESPHome 2026.x).
- **Hot water**: Off / Normal (50 °C) / Boost (65 °C)
- **Electric heating**: Off / 1 / 2 / 3 kW
- **Gas heating**: on/off
- **Power**: panel on/off
- **Heat source priority**: Electric / Gas
- **Sensors**: room, heater, hot water and PCB temperatures, electric power, burner fan speed (RPM), battery voltage
- **Room sensors**: sensor in use (1 "Sofa" / 2 "Bed"), day/night zone, connected sensors (read only)
- **Diagnostics**: LIN bus active, panel connected to iNet, command pending

The component also exposes getters and commands for your own lambdas:
`get_target_temp()`, `get_room_temp()`, `get_boiler_setpoint()`, `get_mode()`, `get_electric_power()`, `get_battery_voltage()`, `get_heater_temp()`, `get_water_temp()`, `get_pcb_temp()`, `get_fan_rpm()`, `get_on()`, `set_target_temp(float)`, `set_water_mode(0|1|2)`, `set_energy(bool gas, int kw)`, `set_on(bool)`, `get_priority()`, `set_priority(bool gas)`, `get_sensor_in_use()`, `get_day_zone()`, `get_sensors_mask()`.

## Bus monitor (`alde-monitor.yaml`)

A standalone configuration that only **listens** to the bus and decodes the cyclic frames into sensors. It needs no external component. Every frame that changes is logged as `ID 0xNN changed: …`. Change a setting on the panel and watch which bytes move. Messages to and from the iNet box (NAD 03) are logged as `iNet ID 0x3C/0x3D: …`. It is useful for reverse engineering other panels or heaters, and is safe to run next to an original iNet box.

## Known limitations

- The day/night zone and the night schedule are read only.
- The panel's CI Bus socket and the heater's outdoor sensor input have not been explored.
- The on/off byte of the command and some status fields are not fully understood.

## Credits

- Protocol background: [WomoLIN](https://github.com/muccc/WomoLIN), [inetbox.py](https://github.com/danielfett/inetbox.py), [inetbox2mqtt](https://github.com/mc0110/inetbox2mqtt), [esphome-truma_inetbox](https://github.com/Fabian-Schmidt/esphome-truma_inetbox) and the community "Truma and CI LIN decoder" spreadsheet.
- RJ12 plug photo: Daniel Fett, [inetbox.py](https://github.com/danielfett/inetbox.py) (GPL-3.0).
- PCB connector footprints: Würth Elektronik libraries.
- Developed by Marco ([gozzoli.ch](https://www.gozzoli.ch)) with the help of Claude.

## License

[GPL-3.0](LICENSE). Not affiliated with, or endorsed by, Alde or Truma. The names are used only to describe compatibility.
