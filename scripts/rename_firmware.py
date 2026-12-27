"""
PlatformIO post-build script: copy firmware.bin to convenient artifact names
in the same build directory.

  .pio/build/default/firmware-x3-x4.bin
  .pio/build/x4-pro/firmware-x4-pro.bin
  .pio/build/x4-classic/firmware-x4-classic.bin

With CROSSINK_RELEASE_VERSION set, also firmware-<device>-v<version>.bin.
"""

import os
import re
import shutil


def rename_firmware(source, target, env):
    src = str(target[0])
    device_type = env.GetProjectOption('custom_firmware_device_type')
    names = [f'firmware-{device_type}.bin']
    version = os.environ.get('CROSSINK_RELEASE_VERSION', '').strip().lstrip('v')
    if version:
        names.append(f"firmware-{device_type}-v{re.sub(r'[^A-Za-z0-9._-]+', '-', version)}.bin")
    for name in names:
        dst = os.path.join(os.path.dirname(src), name)
        shutil.copy(src, dst)
        print(f'Firmware copied to: {dst}')


Import('env')  # noqa: F821  # type: ignore[name-defined]
env.AddPostAction('$BUILD_DIR/${PROGNAME}.bin', rename_firmware)  # noqa: F821  # type: ignore[name-defined]
