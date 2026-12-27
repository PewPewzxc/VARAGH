#!/usr/bin/env python3
"""The owner's rule: with NOTHING added to the card, Persian, German and English render perfectly.

  python test/emulator/bare_languages.py x4pro|x3 [step ...]

Builds a card holding only three small test books (no fonts, packs or dictionaries), runs the given
eink-qemu steps (default: open the first book and turn pages) and leaves the pictures in
.pio/emu-check/bare-<reader>/run/shots. Look at them: joining, right-to-left, missing letters.
"""
import os
import shutil
import sys
import zipfile
from pathlib import Path

from check import QEMU, READERS, REPO, START, WORK, sh

DE = [
    "Die Straßenbahnhaltestelle liegt gegenüber der Bäckerei. Über fünfzig Fußgänger überqueren täglich die Brücke.",
    "Groß geschrieben: STRAẞE, MAẞ, GRÖẞE. Klein: straße, maß, größe. Anführung: „Hallo“ und ‚ja‘.",
    "Donaudampfschifffahrtsgesellschaftskapitän und Rechtsschutzversicherungsgesellschaften sind lange Wörter, "
    "die am Zeilenende richtig getrennt werden müssen.",
    "<b>Fett: Äpfel, Öl, Übung, Fuß.</b> <i>Kursiv: Äpfel, Öl, Übung, Fuß.</i> <b><i>Beides: Grüße.</i></b>",
]
FA = [
    "کتاب‌خانهٔ کوچک ما پر از کتاب‌های خواندنی است. پنج گربه زیر چتر ژاله خوابیده‌اند.",
    "خانۀ دوست کجاست؟ لالهٔ سرخ. مسئله، رؤیا، مؤمن، آب، إن شاءالله.",
    "عددها: ۰۱۲۳۴۵۶۷۸۹ و 2026؛ «گیومه» و ویرگول، پرسش؟ می‌روم، نمی‌دانم.",
    "<b>پررنگ: گل و پرنده در باغ.</b> <i>کج: گل و پرنده در باغ.</i> <b><i>هر دو: چشمه و ژرفا.</i></b>",
    "فارسی with English and Deutsch in one line: کتاب (book, Buch) خوب است.",
]
EN = [
    "The quick brown fox jumps over the lazy dog. “Quotes”, ‘single’ — dashes… and ligatures: office, fluffy.",
    "<b>Bold: Pride and Prejudice.</b> <i>Italic: Pride and Prejudice.</i> <b><i>Both: Pride.</i></b>",
]
BOOKS = [  # file name, title, language, direction, chapter heading, paragraphs
    ("a-Deutsch Prüfung.epub", "Größe und Maß", "de", "ltr", "Über die Straße", DE),
    ("b-کتاب فارسی.epub", "کتاب آزمایشی فارسی", "fa", "rtl", "فصل یکم: خانهٔ دوست", FA),
    ("c-English.epub", "Plain English", "en", "ltr", "Chapter one", EN),
]


def make_book(path, title, lang, direction, heading, paragraphs):
    page = (f'<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml" xml:lang="{lang}" '
            f'dir="{direction}"><head><title>{title}</title></head><body><h1>{heading}</h1>'
            + "".join(f"<p>{p}</p>" for p in paragraphs * 2) + "</body></html>")
    opf = (f'<?xml version="1.0" encoding="utf-8"?><package xmlns="http://www.idpf.org/2007/opf" version="3.0" '
           f'unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">{lang}'
           f'-test</dc:identifier><dc:title>{title}</dc:title><dc:language>{lang}</dc:language></metadata><manifest>'
           '<item id="c" href="c.xhtml" media-type="application/xhtml+xml"/>'
           '<item id="n" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>'
           f'<spine page-progression-direction="{direction}"><itemref idref="c"/></spine></package>')
    nav = ('<?xml version="1.0" encoding="utf-8"?><html xmlns="http://www.w3.org/1999/xhtml" '
           'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>nav</title></head><body><nav epub:type="toc"><ol>'
           f'<li><a href="c.xhtml">{heading}</a></li></ol></nav></body></html>')
    container = ('<?xml version="1.0"?><container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container">'
                 '<rootfiles><rootfile full-path="content.opf" media-type="application/oebps-package+xml"/>'
                 "</rootfiles></container>")
    with zipfile.ZipFile(path, "w") as z:
        z.writestr("mimetype", "application/epub+zip", compress_type=zipfile.ZIP_STORED)
        for name, text in (("META-INF/container.xml", container), ("content.opf", opf), ("c.xhtml", page),
                           ("nav.xhtml", nav)):
            z.writestr(name, text, compress_type=zipfile.ZIP_DEFLATED)


def main():
    reader = sys.argv[1]
    build, machine, extra = READERS[reader]
    out = WORK / f"bare-{reader}"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    img = out / "card.img"
    books = []
    for name, *rest in BOOKS:
        make_book(out / name, *rest)
        books.append(out / name)
    for cmd in (["new", img], ["put", img, *books]):
        r = sh(QEMU, "sd", *cmd)
        if r.returncode:
            sys.exit(f"card build failed: {r.stderr.strip()[-300:]}")
    steps = ["ready", *START[reader], *sys.argv[2:]]
    (out / "steps.txt").write_text("\n".join(steps) + "\n", encoding="utf-8")
    saved = os.environ.get("VARAGH_EMU_FIRMWARE")
    firmware = [saved, "--partitions", REPO / "partitions.csv"] if saved else [REPO / ".pio/build" / build]
    r = sh(QEMU, "run", *firmware, "--machine", machine, *extra, "--sd", img, "--sd-in-place",
           "--turbo", "--quiet", "--out", out / "run", "--script", out / "steps.txt")
    img.unlink(missing_ok=True)
    print(f"exit {r.returncode}", (r.stderr or "")[-300:])
    print("\n".join(str(p) for p in sorted((out / "run/shots").glob("*.png"))))


if __name__ == "__main__":
    main()
