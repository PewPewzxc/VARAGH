---
title: Testing & Debugging
parent: Development
nav_order: 4
---

# Testing and Debugging

VARAGH runs on real hardware, so debugging usually combines local build checks, simulator checks, and on-device logs.

## Local checks

Make sure `clang-format` 21+ is installed and available in `PATH` before running the formatting step.
If needed, see [Getting Started](./getting-started.md).

```sh
clang-format -i <changed .cpp/.h files>
cmake -S test -B .pio/ht -G Ninja && ninja -C .pio/ht && ctest --test-dir .pio/ht   # tests on the PC
pio run -e default        # and x4-pro, x4-classic
python test/emulator/check.py --help   # screens of a real firmware file, compared with saved pictures
```

`pio run` without `-e` builds the firmware of all three readers.

## Flash and monitor

Flash firmware:

```sh
pio run -e default --target upload
```

Open serial monitor:

```sh
pio device monitor
```

Optional enhanced monitor:

```sh
python3 -m pip install pyserial colorama matplotlib
python3 scripts/debugging_monitor.py
```

## Useful bug report contents

- Firmware version and build environment
- Exact steps to reproduce
- Expected vs actual behavior
- Serial logs from boot through failure
- Whether issue reproduces after clearing the affected book cache or using **Clear Reading Cache**

## Common troubleshooting references

- [Common Issues](../troubleshooting.md)
