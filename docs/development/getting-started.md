---
title: Getting Started
parent: Development
nav_order: 1
---

# Getting Started

This guide helps you build VARAGH yourself.

## Prerequisites

- PlatformIO Core (`pio`) or VS Code + PlatformIO IDE
- Python 3.10 or newer
- `clang-format` 21+ in your `PATH` (code style is defined in `.clang-format`)
- USB-C cable
- An Xteink X4 Pro, X4 Classic, X3 or X4 for testing

If formatting fails with either of these errors, install clang-format 21:

- `clang-format: No such file or directory`
- `.clang-format: error: unknown key 'AlignFunctionDeclarations'`

Examples:

```sh
# Debian/Ubuntu (try this first)
sudo apt-get update && sudo apt-get install -y clang-format-21

# If the package is unavailable, add LLVM apt repo and retry
wget https://apt.llvm.org/llvm.sh
chmod +x llvm.sh
sudo ./llvm.sh 21
sudo apt-get update
sudo apt-get install -y clang-format-21

# macOS (Homebrew)
brew install clang-format
```

Then verify:

```sh
clang-format-21 --version
```

The reported major version must be 21 or newer.

## Get the source

Take `varagh-*-full-source.zip` from a [release](https://github.com/PewPewzxc/VARAGH/releases). It holds
the display library `freeink-sdk` in the version VARAGH needs. A plain `git clone` works only if that
library can be downloaded too (`git submodule update --init --recursive`).

## Build

**On Windows set these two first**, in every terminal. Without them the build can stop without a message
and hang for ever:

```sh
export PYTHONUTF8=1 PYTHONIOENCODING=utf-8                    # Git Bash
$env:PYTHONUTF8 = "1"; $env:PYTHONIOENCODING = "utf-8"        # PowerShell
```

```sh
pio run -e x4-pro       # X4 Pro                 -> .pio/build/x4-pro/firmware-x4-pro.bin
pio run -e x4-classic   # X4 Classic             -> .pio/build/x4-classic/firmware-x4-classic.bin
pio run -e default      # X3 and the original X4 -> .pio/build/default/firmware-x3-x4.bin
```

The first build downloads the compiler and takes a long time. Each build checks the size of the firmware
and fails when it outgrows its budget in `platformio.ini` (`custom_firmware_budget`).
Set the version number in `platformio.ini` (`[crossink] version`).

The menu languages that are not built in are written to `.pio/lang-packs/<env>/`. They belong to
one build: a release needs its own set. Where the reader downloads them: `src/network`, search for
`PewPewzxc`.

## Install

Copy the `.bin` to the SD card and use **Settings → Device → SD Card Firmware Update**, or over USB:

```sh
pio run -e x4-pro --target upload
```

## Validation

```sh
clang-format -i <changed .cpp/.h files>
cmake -S test -B .pio/ht -G Ninja && ninja -C .pio/ht && ctest --test-dir .pio/ht   # tests on the PC
```

## What to read next

- [Architecture Overview](./architecture.md)
- [Testing and Debugging](./testing-debugging.md)
