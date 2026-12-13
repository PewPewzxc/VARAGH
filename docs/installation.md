---
title: Installation
nav_order: 2
---

# Installing VARAGH

## Which file

Download the file for your reader from the newest
[VARAGH release](https://github.com/PewPewzxc/VARAGH/releases/latest):

| Reader | File |
|---|---|
| Xteink X4 Pro | `firmware-x4-pro.bin` |
| Xteink X4 Classic | `firmware-x4-classic.bin` |
| Xteink X3 and the original X4 | `firmware-x3-x4.bin` |

A file for another reader does not work. Books and other files on the SD card are kept.
To be able to return, first read [Try VARAGH and go back](#try-varagh-and-go-back).

## The reader already runs VARAGH, CrossInk or CrossPoint

1. Copy the file to the SD card, in any folder.
2. Open **Settings → General → SD Card Firmware Update** (in CrossInk and CrossPoint the
   entry may be in another settings group).
3. Choose the file and confirm. Keep the reader charged and do not switch it off. It
   restarts with the new version.

Later versions: **Settings → General → Check for Updates** downloads the newest VARAGH
release over Wi-Fi.

## The reader still has the original Xteink firmware

### Over USB, with the browser

The CrossPoint project's web installer also accepts other firmware files.

1. Open [crosspointreader.com/install](https://crosspointreader.com/install) in Chrome or Edge
   on a computer and choose your reader.
2. Under **Advanced options** choose **Custom .bin** and select the VARAGH file. Do not pick
   one of the listed CrossPoint versions: that installs CrossPoint, not VARAGH.
3. Connect the reader with a USB cable that supports data, and follow the steps shown.
4. If the old firmware still starts afterwards, install the same file a second time.

### USB installation is disabled on the reader

Some Xteink readers are sold with USB installation switched off.

- **X3 and the original X4:** rename `firmware-x3-x4.bin` to `update.bin` and copy it to the
  top folder of the SD card. Connect the charger, then hold Power and Up (on the X3, the top
  left button) until the update starts.
- **X4 Pro and X4 Classic:** see CrossPoint's
  [other ways to install](https://crosspointreader.com/unlock). Their tools install CrossPoint
  first; then install VARAGH from the SD card as described above.

## Try VARAGH and go back

1. **Before you start,** note which firmware the reader runs now, and keep its installation
   file if you have it.
2. **Use a spare SD card** for the test and put the original card aside. VARAGH keeps its
   settings, reading positions and highlights in a hidden folder on the card
   (`.crosspoint`), and other firmware may use the same folder. With a spare card your
   original data stays untouched.
3. **To go back to CrossInk or CrossPoint,** install its file from the SD card
   (**Settings → General → SD Card Firmware Update**). VARAGH warns that this replaces it.
4. **To go back to the original Xteink firmware,** open
   [crosspointreader.com/install](https://crosspointreader.com/install), choose your reader and
   pick **XTEINK Factory Firmware**. This needs USB installation to be possible on your reader.
5. Put the original SD card back.

## Command line

For people who know `esptool`. Connect the reader over USB and write the file to `0x10000`:

```sh
pip3 install esptool

# X4 Pro and X4 Classic (ESP32-S3)
esptool.py --chip esp32s3 --port <port> --baud 921600 write_flash 0x10000 firmware-x4-pro.bin

# X3 and the original X4 (ESP32-C3)
esptool.py --chip esp32c3 --port <port> --baud 921600 write_flash 0x10000 firmware-x3-x4.bin
```

The port is for example `COM5` on Windows, `/dev/ttyACM0` on Linux and `/dev/cu.usbmodem2101`
on macOS. The reader has two firmware slots, and this writes the first one. If the old firmware
still starts, it runs from the second slot: use the web installer instead.

## Copy books over USB

On the X4 Pro, **Home → File Transfer → USB Drive** shows the SD card on the computer. Eject the
drive on the computer before you unplug the cable.
