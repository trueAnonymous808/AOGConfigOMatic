# Firmware sources (modified)

The sources of the firmwares in [`../Firmwares/AgOpenGPS-OTA-RawGNSS`](../Firmwares/AgOpenGPS-OTA-RawGNSS): AgOpenGPS Teensy 4.1
firmwares with a GNSS bridge and a network firmware update added for AgIO. Their own behaviour is unchanged
otherwise.

| Folder | Original | Built as |
|---|---|---|
| `AIO_v4_Firmware` | [AgOpenGPS Boards](https://github.com/AgOpenGPS-Official/Boards) `TeensyModules/AIO v4 Firmware`, commit `c8a3da7` | `All-In-One/AIO v4 (OTA & RawGNSS).hex` |
| `Autosteer_gps_teensy_v2_5` | AgOpenGPS Boards `TeensyModules/AIO v2.5/Firmware`, commit `c8a3da7` | `All-In-One/AIO v2.5 (OTA & RawGNSS).hex` |
| `AIO_v4_CANBUS_Firmware` | AgOpenGPS Boards `CANBUS/CANBUS Firmware/AIO_v4_CANBUS_Firmware`, commit `c8a3da7` | `CANBUS/CANBUS All-In-One (OTA & RawGNSS).hex`, and with `isAllInOneBoard` off `CANBUS/CANBUS CommonRail (OTA & RawGNSS).hex` (Tony's board) |
| `Keya_chriskinal` | [chriskinal/AOG_Teensy_UM982](https://github.com/chriskinal/AOG_Teensy_UM982) branch `Dual-Autoconf-KeyaV2` (see `SOURCE.txt`) | `Keya/Keya (OTA & RawGNSS).hex` |

All of them are GPL-3.0, as their originals; these modified sources are published with the firmwares built from them.

The other firmwares Config-O-Matic offers (Keya variants, the TM171 CANBUS betas, the brand fixes, the utilities)
have no modified version here. Sources of firmwares with a TM171 are published elsewhere, for example
[gunicsba/AgOpenGPS_Boards](https://github.com/gunicsba/AgOpenGPS_Boards) (branch `TM171_univ`, GPL-3.0). The TM171
reader here (`common/AogTm171.h`) is written anew from the packet format.

## What was added

- `common/AogGnssBridge.h` sits between the GNSS receiver's serial port and the firmware's NMEA parser:
  - NMEA text goes on to the parser as before;
  - raw measurement frames of the position receiver (RTCM 3 MSM and ephemerides, u-blox RXM-RAWX / RXM-SFRBX)
    go to AgIO over UDP (port 9999) unchanged, for TDCP in AgOpenGPS;
  - the receivers' answers to configuration commands (Unicore `$command,...`, `#...` logs; u-blox ACK/NAK, MON,
    CFG) go to AgIO in PGN 0xB0: `80 81 78 B0 len port bytes... crc`;
  - a Unicore `$xxHPR` sentence (UM982 dual antenna) becomes the dual heading and roll, as an F9P RELPOSNED does
    (in the AgOpenGPS Boards firmwares; the Keya firmware handles HPR itself).
- `common/AogNetUpdate.h`: firmware update over Ethernet (UDP port 2235, answers in PGN 0xB1). The new image is
  received into the upper half of the flash (0x60400000) while the program runs on, checked (CRC-32, Teensy 4 boot
  header) and only then copied over the program from RAM, after which the Teensy restarts. Power lost during that
  copy (a few seconds) leaves the Teensy to be programmed over USB again; its bootloader is a separate chip.
- `common/AogGnssAutoBaud.h` finds each receiver (position and heading) at whatever speed it is set to:
  - while valid data comes (NMEA / Unicore lines with a good checksum, UBX or RTCM 3 frames with a good checksum)
    nothing is touched; after power on it waits 10 s (a UM982 is slow to start), later 3 s without valid data;
  - then it listens at 460800, 115200, 38400, 9600, 230400, 921600, 57600 and 19200 baud in turn (1.5 s each),
    asking at each who is there (u-blox UBX-MON-VER poll, Unicore `VERSIONA`; each kind ignores the other's);
  - found at another speed: the receiver is set to the firmware's speed (u-blox `CFG-VALSET` to RAM, BBR and
    flash; Unicore `CONFIG COM1` + `SAVECONFIG`), the port follows and it is checked. A receiver that does not take
    the setting is used at its own speed;
  - the position receiver, when found at another speed or when it sends valid data but no GGA, also gets what
    AgOpenGPS needs: GGA and VTG on that port at 10 Hz and RTCM 3 corrections taken in (once per start);
  - nothing found: back to the firmware's speed, a new search every 15 s;
  - not in the pass-through / forwarding modes (v2.5 USB pass-through, CANBUS GPS forwarding, Keya
    `udpPassthrough`): there the configuration tool or the user owns the receiver.
  - port search (`common/AogGnssPorts.h`): when the position receiver is not found on its usual port, it is looked
    for on the other serial ports the firmware leaves free or knows, each at each speed (up to about a minute):
    Keya: Serial7, Serial2, Serial1, Serial3; AIO v4: Serial7, Serial2, Serial1, Serial3; AIO v2.5:
    Serial7, Serial2, Serial3 (this replaces its old Serial2 / Serial7 swap); CANBUS All-In-One: Serial7, Serial2,
    Serial3; CANBUS CommonRail: Serial3, Serial7. Only on the usual port does it ask; on the others it listens until
    a receiver is heard. RTCM alone is never taken for a receiver there (a correction radio may be wired there). The
    heading receiver's port is skipped while a heading receiver sends there; found on it, the heading receiver is
    looked for on the usual GPS port instead. Found on the radio's port, the radio input stops. The port it was
    found on is kept in EEPROM (bytes 300-301), so the next start begins there without a search. A receiver that
    was on a port (or the saved one) is looked for only on that port for the first minute of a silence (settings
    saved, receiver restarted, unplugged for a moment); only then on the other ports. The USB serial log
    says where it was found.
  Host tests with a simulated receiver: `tests\run-tests.ps1` (needs a host g++, e.g. MSYS2).
- `common/AogTm171.h`, `common/AogTm171Ports.h`: a SYD TM171 IMU is found by itself, nothing to set:
  - on the serial IMU port (Serial5, 115200 baud; AIO v4, Keya, both CANBUS), and in the socket of the heading
    receiver when none is there (an adapter in the free F9P socket; AIO v4, Keya, CANBUS All-In-One, AIO v2.5). When the
    position receiver is found in the heading receiver's socket, the TM171 is found in the position receiver's;
  - taken after three good packets (CRC-16), never while the module steers. The first time in a receiver's socket this
    takes up to about half a minute; the place is kept in EEPROM (byte 302), and the next start has it at once;
  - once taken it is the IMU until the next start, also when a BNO08x is on the board. Silent for 0.5 s: no IMU
    heading and no roll, until it sends again;
  - its yaw goes on as it is (0..360), its roll as the roll, or its pitch when "Y axis" is set in AgOpenGPS;
    the direction of the yaw and the sign of the roll **have not been tried on a real TM171 with these firmwares yet**.
- Keya: a BNO08x in RVC (serial) mode on Serial5 is read as well, as in the AiO firmware (I2C first). Serial5 is only
  listened to, its TX pin is let go.
- AIO v4 with a dual antenna and an I2C BNO08x: the IMU's readings no longer overwrite the dual heading and roll that
  wait for the PAOGI sentence.
- `zGnssBridge.ino` in each sketch: the glue. Bytes for the position receiver come on the NTRIP port 2233 as before;
  for the heading receiver (GPS2, dual F9P) on UDP port 2234.
- The position receiver's serial receive buffer is 8 KB (raw measurements make the stream several times larger),
  and the loop reads all waiting bytes (up to 1024) per pass instead of one.
- AIO_v4_CANBUS_Firmware: only the Panda / dual GPS modes use the bridge; the forwarding modes are unchanged.
- Every firmware works with any of the receivers, single or dual antenna, and finds out which as it runs: a single
  F9P or UM982 (GGA/VTG), a UM982 dual antenna (HPR), or two F9Ps (the second one's NAV-RELPOSNED on GPS2). Dual
  mode only while a fixed dual heading comes; without one for 1.5 s (a single antenna, or the heading lost) the
  position goes on as with a single antenna (PANDA), so it never stops.
- Keya: from chriskinal's UM982 Keya firmware, made universal: the single / dual mode is found as it runs (it was
  fixed to dual), and a second F9P on Serial2 is read as in the AIO firmware. Its automatic UM982 set-up (when
  switched on) turns the raw measurements for TDCP on as well.

## UM982 dual antenna (AgOpenGPS Boards firmwares)

The receiver is expected to be set up as Config-O-Matic's `ConfigUM982D.txt` does (`CONFIG HEADING OFFSET 90.0`,
`CONFIG HEADING TRACTOR`, `GPHPR COM1 0.1`): the HPR heading is the tractor's heading already. The roll is the HPR
roll field, or the pitch when the roll field is 0. **Not tried on a tractor yet** - check heading and roll sign.

## Building

The shared parts (`common/AogGnssBridge.h`, `common/AogNetUpdate.h`, `common/AogImuSummary.h`, `common/AogGnssAutoBaud.h`, `common/AogGnssPorts.h`, `common/AogTm171.h`, `common/AogTm171Ports.h`) are kept only in `common/`; `build.ps1`
copies them into each sketch before it builds (open a sketch in the Arduino IDE after one `build.ps1` run, or copy
them by hand).

`build.ps1` (PowerShell) builds them all and writes the .hex files to `../Firmwares/AgOpenGPS-OTA-RawGNSS` (and the OTA-only set to `../Firmwares/AgOpenGPS-OTA`, see below). Once those are
committed and pushed, the AgIO module configurator (AgIO > Settings > Module configurator) downloads them.

It needs `arduino-cli` with the Teensy package **1.57.3** (these firmwares do not build with 1.58 or later:
`addMemoryForRead` moved) and the `SimpleKalmanFilter` library for the UM982 firmware:

```
arduino-cli config add board_manager.additional_urls https://www.pjrc.com/teensy/package_teensy_index.json
arduino-cli core install teensy:avr@1.57.3
arduino-cli lib install SimpleKalmanFilter
```

## The OTA-only set (original code plus the network update)

Besides the modified firmwares above, `build.ps1` builds a second set into [`../Firmwares/AgOpenGPS-OTA`](../Firmwares/AgOpenGPS-OTA):
the **pristine originals plus the firmware update over Ethernet and nothing else** (no GNSS bridge, no raw GNSS, no
auto-baud / port search, no IMU summary, no steer-safety additions). They are named `... (OTA)`.

| Folder | Original | Built as |
|---|---|---|
| `AIO_v4_OTA` | AgOpenGPS Boards `TeensyModules/AIO v4 Firmware/AIO_v4_Firmware`, commit `c8a3da7` | `All-In-One/AIO v4 (OTA).hex` |
| `Autosteer_gps_teensy_v2_5_OTA` | AgOpenGPS Boards `TeensyModules/AIO v2.5/Firmware/Autosteer_gps_teensy_v2_5`, commit `c8a3da7` | `All-In-One/AIO v2.5 (OTA).hex` |
| `AIO_v4_CANBUS_OTA` | AgOpenGPS Boards `CANBUS/CANBUS Firmware/AIO_v4_CANBUS_Firmware`, commit `c8a3da7` | `CANBUS/CANBUS All-In-One (OTA).hex`, and with `isAllInOneBoard` off `CANBUS/CANBUS CommonRail (OTA).hex` |
| `Keya_OTA` | chriskinal/AOG_Teensy_UM982 `eef5719` (see `SOURCE.txt`), for two antennas only | `Keya/Keya (OTA).hex` |

`Keya (OTA)` passes a position on only together with the heading sentence (`HPR`) of a UM982 with two antennas, as its
original does. With one antenna use `Keya (OTA & RawGNSS)`.

Each folder is the original, byte for byte, with only these differences:

- the main `.ino` is named after its folder (Arduino requires it; for Keya the PlatformIO `src/` was turned into a
  sketch, nothing else);
- two lines in the main sketch: `netUpdateSetup();` after the Ethernet start and `netUpdatePoll();` in `loop()`;
- one new file, `zNetUpdate.ino`: the `AogNetUpdate` object (`common/AogNetUpdate.h`, copied in by `build.ps1`), the
  name `"<board> (OTA), <build date and time>"`, and the two safety functions the update needs:
  - allowed only while `watchdogTimer >= WATCHDOG_THRESHOLD` (autosteer off) and `gpsSpeed < 0.5` (the tractor stands),
    otherwise the update is answered Busy;
  - right before erasing and installing, the steering outputs are switched off with the original's own variables and
    functions (`watchdogTimer`, `pwmDrive` + `motorDrive()`, the driver's enable / relay pin; CANBUS:
    `intendToSteer`, `VBus_Send()`).

AgIO recognises both kinds by the name (` (OTA & RawGNSS), ` or ` (OTA), `), and an `AIO v4 (OTA)` and an
`AIO v4 (OTA & RawGNSS)` are the same board, so one can be updated over the network into the other.
