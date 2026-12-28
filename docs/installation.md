---
title: Installation
nav_order: 2
---

# Installing VARAGH

VARAGH is not being maintained for the foreseeable future: version 1.6.0 is the last version for now, so
do not expect fixes after it. You install it at your own risk. Installing replaces the firmware; the books on the SD card stay.

## Which file

Download the file for your reader from the
[VARAGH releases](https://github.com/PewPewzxc/VARAGH/releases):

| Reader | File |
|---|---|
| Xteink X4 Pro | `firmware-x4-pro.bin` |
| Xteink X4 Classic | `firmware-x4-classic.bin` |
| Xteink X3 and the original X4 | `firmware-x3-x4.bin` |

A file for another reader does not work. To be able to return, read
[Going back](#going-back) **before** you install.

## From VARAGH, CrossInk or CrossPoint

1. Copy the file to the SD card.
2. Open **Settings → Device → SD Card Firmware Update** (**Settings → General** or **System** in
   VARAGH before 1.6.0, CrossInk and CrossPoint).
3. Choose the file and confirm. Charge the reader first and do not switch it off. It restarts
   with the new version.

**Settings → Device → Check for Updates** does the same over Wi-Fi when the VARAGH page on GitHub has a
newer release.

English, German and Persian menus are built in. The other menu languages are files that belong to one
version: after an update, choose your language again in
**Settings → Language & Dictionaries → Language**, and the reader downloads the right file.

## From the original Xteink firmware

You need a computer, a USB cable that carries data, and a reader on which USB installation is
allowed. Some readers are sold with it switched off; see [below](#usb-installation-is-switched-off).

The tool is Espressif's `esptool` (Espressif makes the chip in the reader). Install
[Python](https://www.python.org/downloads/), then in a terminal:

```sh
pip install esptool
```

Connect the reader and wake it up. `esptool` finds the port and the chip by itself; if it finds more than
one port, add `--port COM5` (Windows), `--port /dev/ttyACM0` (Linux) or
`--port /dev/cu.usbmodem2101` (macOS), with your own number, after `esptool`.

**1. Keep a copy of everything that is on the reader now.** This is your way back. It takes some minutes:

```sh
python -m esptool --baud 921600 read_flash 0x0 0x1000000 reader-backup.bin
```

The file must be exactly 16,777,216 bytes. It can hold your Wi-Fi password: do not share it.

**2. Write VARAGH** (here for the X4 Pro; take the file for your reader):

```sh
python -m esptool --baud 921600 write_flash 0x10000 firmware-x4-pro.bin
```

**3. Start it.** The reader has two places for firmware, and step 2 fills the first one. This makes the
reader start the first one:

```sh
python -m esptool --baud 921600 erase_region 0xe000 0x2000
```

Unplug the reader and restart it (press Reset, then hold Power).

### USB installation is switched off

- **X3 and the original X4:** rename `firmware-x3-x4.bin` to `update.bin` and copy it to the top
  folder of the SD card. Connect the charger, then hold Power and Up (on the X3, the top left
  button) until the update starts.
- **X4 Pro and X4 Classic:** VARAGH has no way of its own to open such a reader. If the reader
  already runs another community firmware that can install a `.bin` file from the SD card, use that.

## Try it without risk

- The [Reader Simulator](https://pewpewzxc.github.io/reader-simulator/) runs VARAGH in the browser.
- Use a spare SD card for the first days. VARAGH keeps settings, reading positions and highlights in the
  hidden folder `.crosspoint` on the card, and CrossInk and CrossPoint use the same folder.

## Going back

- **To an older VARAGH, CrossInk or CrossPoint:** copy its file to the SD card and install it with
  **Settings → Device → SD Card Firmware Update**. The reader warns that this is another firmware. An
  older version may not understand newer settings and then starts with its own defaults.
- **To the original Xteink firmware:** write your own copy back. Only use a copy made on the same reader:

  ```sh
  python -m esptool --baud 921600 write_flash 0x0 reader-backup.bin
  ```

  Without a copy, ask Xteink for its firmware.
- **If a new version does not start:** the reader returns to the version before by itself, when its
  start program supports that. If the screen stays as it was, press Reset, then hold Power.

Put your original SD card back afterwards.

## Copy books over USB

On the X4 Pro, **Home → File Transfer → USB Drive** shows the SD card on the computer. Eject the
drive on the computer before you unplug the cable.
