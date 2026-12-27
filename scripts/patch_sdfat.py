"""PlatformIO post: script: three small fixes in SdFat 2.3.1 (CrossPoint #3685 and #4150).

1. A failed sector read may have overwritten the cached sector: forget it, or the wrong bytes could
   later be written back to the card.
2. USE_SEPARATE_FAT_CACHE can be set from platformio.ini.
3. With that second cache, write the FAT before the directory. The other way round, a power cut between
   the two leaves a file pointing at space the card still counts as free.

Runs as a post: script, after PlatformIO has installed the libraries. Any unknown source stops the build.
"""

from pathlib import Path

Import("env")  # noqa: F821 -- supplied by SCons

PATCHES = (
    ("src/common/FsCache.cpp",
     """      if (!m_blockDev->readSector(sector, m_buffer)) {
""",
     """      if (!m_blockDev->readSector(sector, m_buffer)) {
        // A failed transfer may have overwritten the old cached sector.
        invalidate();
"""),
    ("src/SdFatConfig.h",
     """#ifdef __arm__
#define USE_SEPARATE_FAT_CACHE 1
#else  // __arm__
#define USE_SEPARATE_FAT_CACHE 0
#endif  // __arm__
""",
     """#ifndef USE_SEPARATE_FAT_CACHE
#ifdef __arm__
#define USE_SEPARATE_FAT_CACHE 1
#else  // __arm__
#define USE_SEPARATE_FAT_CACHE 0
#endif  // __arm__
#endif  // USE_SEPARATE_FAT_CACHE
"""),
    ("src/FatLib/FatPartition.h",
     "    return m_cache.sync() && m_fatCache.sync() && syncDevice();\n",
     "    return m_fatCache.sync() && m_cache.sync() && syncDevice();\n"),
)


def patch_sdfat(library):
    if "version=2.3.1" not in (library / "library.properties").read_text(encoding="utf-8").splitlines():
        raise RuntimeError("Review scripts/patch_sdfat.py for this SdFat version")
    for relative, before, after in PATCHES:
        path = library / relative
        text = path.read_text(encoding="utf-8")
        if text.count(after) == 1:
            continue
        if text.count(before) != 1:
            raise RuntimeError(f"Unexpected SdFat source, not patched: {path}")
        path.write_text(text.replace(before, after), encoding="utf-8", newline="\n")
        print(f"Patched SdFat: {relative}")


# PioArduino's first C3 pass only rebuilds the SDK and has no libraries.
if env.get("ARDUINO_LIB_COMPILE_FLAG") != "Build":  # noqa: F821
    patch_sdfat(Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env["PIOENV"] / "SdFat")  # noqa: F821
