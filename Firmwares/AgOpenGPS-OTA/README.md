# AgOpenGPS firmwares (OTA)

The original AgOpenGPS Teensy 4.1 firmwares with **one** thing added: the firmware update over Ethernet from AgIO.
Nothing else is changed: no raw GNSS, no receiver commands, no receiver search, no extra PGNs.

| Firmware | For | Original |
|---|---|---|
| `All-In-One/AIO v4 (OTA)` | AiO v4.x boards | AgOpenGPS Boards, AIO v4 Firmware |
| `All-In-One/AIO v2.5 (OTA)` | AiO v2.5 boards | AgOpenGPS Boards, AIO v2.5 Firmware |
| `CANBUS/CANBUS All-In-One (OTA)` | CANBUS steering tractors, AiO board | AgOpenGPS Boards, CANBUS Firmware |
| `CANBUS/CANBUS CommonRail (OTA)` | CANBUS steering tractors, Tony's (CommonRail) board | AgOpenGPS Boards, CANBUS Firmware (`isAllInOneBoard` off) |
| `Keya/Keya (OTA)` | Keya steering motor (CAN), AiO board, **two antennas only** (see below) | chriskinal/AOG_Teensy_UM982, Dual-Autoconf-KeyaV2 |

**`Keya (OTA)` needs two antennas:** as its original, it passes a position on only together with the heading sentence
(`HPR`) of a UM982 with two antennas. With one antenna AgOpenGPS gets no position from it. Use `Keya (OTA & RawGNSS)` from
[`../AgOpenGPS-OTA-RawGNSS`](../AgOpenGPS-OTA-RawGNSS) then, it works with one antenna and with two.

What is added to each:

- firmware update over Ethernet from AgIO (UDP port 2235): once one of these is on the Teensy (over USB), later
  firmwares go on without opening the box. The new one is received apart from the running program and installed only
  after its CRC-32 checks out; do not switch off during the last ~30 seconds (installing).
- the update is refused (Busy) while autosteer is on or the tractor moves, and the steering outputs are switched off
  right before the old firmware is erased and replaced.

The firmware reports itself as `<board> (OTA), <build date>`; AgIO treats it like the OTA & RawGNSS ones (same board,
network update available). The firmwares with raw GNSS for TDCP are in
[`../AgOpenGPS-OTA-RawGNSS`](../AgOpenGPS-OTA-RawGNSS).

Source and build script (GPL-3.0): [`FirmwareSource`](../../FirmwareSource) in this repository (the `*_OTA` folders).
Built with the Teensy package 1.57.3.
