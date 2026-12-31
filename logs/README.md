# LIN bus captures

Recorded with a Microchip LIN Serial Analyzer (APGDT001) on an Alde Compact 3020 HE with an iNet-ready panel. Columns: time (s), frame ID (PID with parity), data, baud rate, error. "Checksum Error" on `7D` without data is normal: the panel polled a device that is not there.

| File | Content |
|---|---|
| `session-original-inetbox.zip` | Session with the original Truma iNet box |
| `session-esp32-emulation.zip` | 18 minutes with the ESP32 emulating the iNet box, 11 commands |
| `panel-startup-original-inetbox.txt` | Panel start-up, including the iNet box version request |
| `heat-source-priority.txt` | Changing the gas/electric priority |
| `room-sensors.txt` | Room sensors connected and disconnected |
| `day-night-zone.txt` | Switching between day and night zone |
