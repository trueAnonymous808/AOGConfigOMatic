# AOGConfigOMatic

**English** · [Magyar](README.hu.md) · [Русский](README.ru.md)

A helper to easily flash the Teensy and F9P for agOpenGPS

[![Build and release](https://github.com/lansalot/AOGConfigOMatic/actions/workflows/main.yml/badge.svg)](https://github.com/lansalot/AOGConfigOMatic/actions/workflows/main.yml)

> **This is the AgOpenGPS fork of AOGConfigOMatic.** Besides the original firmwares it holds modified ones in
> [`Firmwares/AgOpenGPS-OTA-RawGNSS`](Firmwares/AgOpenGPS-OTA-RawGNSS): AgOpenGPS Teensy firmwares (AIO v4, AIO v2.5, CANBUS
> All-In-One and CommonRail, Keya), each working with any receiver (F9P or UM982, single or dual antenna, found as
> it runs), with additions for AgIO - raw receiver measurements for TDCP in
> AgOpenGPS, receiver (UM982, u-blox F9P) configuration over Ethernet, the UM982 dual antenna heading, and firmware
> update over Ethernet from AgIO (after the first time over USB). Otherwise they work as the originals. Their source
> and build script (GPL-3.0) are in [`FirmwareSource`](FirmwareSource). In this program they have a tab of their
> own, **OTA & RawGNSS** (the Teensy tab keeps the original ones). AgIO's module configurator downloads them
> from here; all the other firmwares it takes from the original repository,
> [lansalot/AOGConfigOMatic](https://github.com/lansalot/AOGConfigOMatic).
>
> A second set, [`Firmwares/AgOpenGPS-OTA`](Firmwares/AgOpenGPS-OTA) (tab **OTA**), is the original code with only the firmware
> update over Ethernet added: AIO v4, AIO v2.5, CANBUS All-In-One and CommonRail, Keya, named `... (OTA)`.
> **`Keya (OTA)` works with two antennas only;** with one antenna use `Keya (OTA & RawGNSS)`.

First of all - full credit to https://github.com/luni64/TeensySharp for this excellent library that makes flashing the Teensy super-simple! And to Jaap van den Handel for his excellent F9P configuration code !

Go to the [Releases](https://github.com/trueAnonymous808/AOGConfigOMatic/releases) page and download the latest. Unzip all of it into a folder of its own and run `AOGConfigOMatic.exe`.
The original program, without the OTA tabs, is at [lansalot/AOGConfigOMatic](https://github.com/lansalot/AOGConfigOMatic/releases).

## Reason for creation

People have had issues with various versions of TeensyDuino (specifically, versions higher than 1.57 causing boot loops) and also in locating different versions of the firmware for specific situations. Also, the F9P configuration is prone to error, as U-Center is not the most friendly of apps at times.

# Setting up the receiver

**Take the receiver off the board and connect it straight to the computer with USB.** Close AgIO and u-center first: a port can
only be used by one program.

1. Open the tab of your receiver: **Ublox** (ZED-F9P) or **UM982**.
2. Choose its port. If you plugged it in after starting the program, press **Rescan Ports**.
3. Press **Connect**. The program tries every usual speed by itself and tells which receiver it found.
4. F9P only: the firmware has to be version 1.13 (green at the top right). If it is not, press **Flash firmware** and wait; it takes
   some minutes, and the cable must stay in. Afterwards the program asks the receiver which firmware it runs.
5. Choose how the receiver is used (one antenna, or which of the two), then press **Configure**.

Every setting waits for the receiver's own answer. At the end the program says how many were taken and that they are saved, names
any the receiver refused, and lists the position messages it now sends, about 10 of each a second. If it says **NOT saved** or that
the receiver does not answer, nothing is broken: look at the cable and the power, connect, and configure again.

With two F9P receivers, do the same with the other one. Tick **Show messages** to see everything the receiver sends.

# Writing a firmware to the Teensy

1. Plug the Teensy in with USB; it appears in the list by itself.
2. Open the tab with the firmware you want (**Teensy**: the original ones, **OTA & RawGNSS**, **OTA**) and choose it.
3. Press **Program!** and leave the cable alone until it says *Finished programming*.

If it fails, close the Arduino IDE, press the white button on the Teensy and try again.

## Your own firmware file

Press **Own .hex file...** and choose it from anywhere on the computer. Files dropped into the `Firmwares` folder beside the program
are listed too (press **Rescan**). A file that is damaged or cut short is refused before anything is written.

# Installing AgOpenGPS

The **AgOpenGPS** tab lists the releases, downloads the chosen one and unpacks it into the folder you pick. The list at the top
switches between the AgOpenGPS these OTA firmwares belong to and the original one. Close AgOpenGPS and AgIO first: while they
run nothing is changed.

# Building and testing

`run-tests.ps1` builds the program and runs its tests; they need no receiver or Teensy.

