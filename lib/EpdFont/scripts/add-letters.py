"""Add letters to the built-in fonts without re-rendering anything else.

ẞ goes into the menu and reading fonts, the Arabic vowel marks and the hamza of ۀ into the menu fonts (the
reading fonts have them in vazirmatn_persian). New glyphs go to the end of the tables, compressed fonts get
one more group for them, so every other glyph keeps its bytes.
Run after convert-builtin-fonts.sh and trim-ui-fonts.py, then run build-scalable-fonts.py.
"""
import re
import subprocess
import sys
from pathlib import Path

SCRIPTS = Path(__file__).resolve().parent
FONTS = SCRIPTS.parent / "builtinFonts"
SHARP_S = (0x1E9E, 0x1E9E)
ARABIC_MARKS = [(0x064B, 0x0655), (0x0670, 0x0670)]


def array(text, name):
    m = re.search(r"(static const \w+ " + name + r"\[\d*\] = \{\n)(.*?)(\};\n)", text, re.S)
    assert m, name
    return m


def body(text, name):
    return array(text, name).group(2)


def add(path, source, ranges):
    name = path.stem
    text = path.read_text(encoding="utf-8")
    if f"// U+{ranges[0][0]:04X}\n" in text:
        return
    command = re.search(r"Command used: fontconvert.py (\S+) (\d+) (.*)", text)
    flags = [f for f in command.group(3).split() if f in ("--2bit", "--compress", "--pnum", "--darken-aa", "--zopfli")]
    intervals = [a for lo, hi in ranges for a in ("--additional-intervals", f"0x{lo:X},0x{hi:X}")]
    new = subprocess.run([sys.executable, "fontconvert.py", name, command.group(2),
                          source or command.group(3).split()[0], "--no-default-intervals", *intervals, *flags],
                         cwd=SCRIPTS, check=True, capture_output=True, text=True).stdout

    def patch(symbol, content, header=None):
        nonlocal text
        m = array(text, name + symbol)
        text = text[:m.start()] + (header or m.group(1)) + content + m.group(3) + text[m.end():]

    def set_count(symbol, old, value):
        nonlocal text
        text, hits = re.subn(rf"(    {name}{symbol},\n    ){old},", rf"\g<1>{value},", text)
        assert hits == 1

    def octets(content):
        return re.findall(r"0x[0-9A-Fa-f]{2}", body(content, name + "Bitmaps"))

    bitmap, extra = octets(text), octets(new)
    glyphs = body(text, name + "Glyphs")
    count = glyphs.count("\n")
    compressed = "--compress" in flags
    if compressed:
        size, letters = re.search(r"\{ 0, (\d+, \d+), (\d+), 0 \}", body(new, name + "Groups")).groups()
        groups = body(text, name + "Groups")
        patch("Groups", groups + f"    {{ {len(bitmap)}, {size}, {letters}, {count} }},\n")
        set_count("Groups", groups.count("\n"), groups.count("\n") + 1)
    offset = 0 if compressed else len(bitmap)
    patch("Glyphs", glyphs + re.sub(r"(\d+) \},", lambda m: f"{int(m.group(1)) + offset} }},", body(new, name + "Glyphs")))
    lines = body(text, name + "Intervals").splitlines()
    rows = [[int(v, 16) for v in re.findall(r"0x\w+", line)] for line in lines]
    for lo, hi in ranges:
        assert all(row[1] < lo or row[0] > hi for row in rows)
        rows.append([lo, hi, count])
        count += hi - lo + 1
    rows.sort()
    patch("Intervals", "".join("    { 0x%X, 0x%X, 0x%X },\n" % tuple(row) for row in rows))
    set_count("Intervals", len(lines), len(rows))
    bitmap += extra
    patch("Bitmaps", "".join("    " + ", ".join(bitmap[i:i + 16]) + ",\n" for i in range(0, len(bitmap), 16)),
          f"static const uint8_t {name}Bitmaps[{len(bitmap)}] = {{\n")
    path.write_text(text, encoding="utf-8", newline="\n")
    print(name, len(extra), "bytes")


for header in sorted(FONTS.glob("lexenddeca_*.h")):
    add(header, None, [SHARP_S])
for header in sorted(FONTS.glob("inter_[0-9]*.h")):
    add(header, None, [SHARP_S])
    weight = "Bold" if "bold" in header.stem else "Regular"
    add(header, f"../builtinFonts/source/NotoSansArabic/NotoSansArabic-{weight}.ttf", ARABIC_MARKS)
