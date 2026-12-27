#!/usr/bin/env python3
"""One-command emulator check: runs every scenario for a reader in eink-qemu and prints ONE line each.

  python test/emulator/check.py x4pro                 all scenarios, compared with the approved pictures
  python test/emulator/check.py x4pro lookup          only that scenario
  python test/emulator/check.py x4pro --bless         approve the pictures of this run as the new reference
  python test/emulator/check.py x4pro --explore 300   300 random taps/keys (seeded), fails on any crash

A scenario is test/emulator/scenarios/<reader>/<name>.steps: eink-qemu steps, one per line, where
@name is replaced by the step of that name in <reader>.taps. `ready` is added in front.
Crashes fail the run (eink-qemu's own check); firmware error lines are counted and printed.
Paths: EINK_QEMU (the exe), VARAGH_EMU_DICT (a StarDict folder), VARAGH_EMU_WORK (scratch folder).
"""
import argparse
import concurrent.futures
import hashlib
import json
import os
import random
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parent.parent
CROSSINK = REPO.parent.parent  # the owner's folder layout: Crossink/github/<repo>
QEMU = os.environ.get("EINK_QEMU", str(CROSSINK / "dev/eink-qemu-0.9.2/qemu/bin/eink-qemu.exe"))
DICT = Path(os.environ.get("VARAGH_EMU_DICT", str(CROSSINK / "sd-card/dictionaries/English-English")))
WORK = Path(os.environ.get("VARAGH_EMU_WORK", str(REPO / ".pio/emu-check")))
READERS = {  # name: (build folder, eink-qemu machine, extra args)
    "x4pro": ("x4-pro", "x4pro", []),
    # eink-qemu has no X4 Classic board: the screen stays blank and taps never arrive, so --explore only shows
    # that the build starts, keeps running and goes to sleep. Everything else needs a real reader.
    "classic": ("x4-classic", "x4pro", []),
    "x3": ("default", "x3", []),
}
# After `ready` the X4 readers may already be in the file list (seen in eink-qemu); the Home key makes the start certain.
START = {"x4pro": ["press:home", "wait:3"], "classic": ["press:home", "wait:3"], "x3": []}
# Firmware lines that are not crashes but mean something went wrong.
ERROR_LINES = re.compile(r"\[ERR\] (?!\[GYR\] SDK IMU not found)|exceeds arena|arena overflow|capacity exceeded|OOM allocating|alloc failed", re.I)


def sh(*args):
    return subprocess.run([str(a) for a in args], capture_output=True, text=True, errors="replace")


def card():
    """The test card, built once: hyphen/Persian/table/footnote book, the sample book, a chosen dictionary."""
    book = WORK / "a-word-select-test.epub"
    sample = CROSSINK / "sd-card/varagh-test/test-book.epub"
    sources = [HERE / "word_select/make_book.py", sample, *sorted(DICT.glob("*"))]
    stamp = hashlib.sha1("|".join(f"{p}:{p.stat().st_size}:{p.stat().st_mtime_ns}" for p in sources).encode()).hexdigest()
    img, mark = WORK / "card.img", WORK / "card.stamp"
    if img.exists() and mark.exists() and mark.read_text() == stamp:
        return img
    WORK.mkdir(parents=True, exist_ok=True)
    img.unlink(missing_ok=True)
    subprocess.run([sys.executable, "-I", str(sources[0]), str(book)], check=True)
    base = next(DICT.glob("*.idx")).stem
    # The reader does nothing on a long-press unless this file names a dictionary (path without .idx).
    (WORK / "dictionary.bin").write_text(f"/dictionaries/{DICT.name}/{base}")
    for cmd in (["new", img], ["put", img, book, sample], ["put", img, WORK / "dictionary.bin", "--to", "/.crosspoint"],
                ["put", img, DICT, "--to", "/dictionaries"]):
        r = sh(QEMU, "sd", *cmd)
        if r.returncode:
            sys.exit(f"card build failed: {r.stderr.strip()[-300:]}")
    mark.write_text(stamp)
    return img


def expand(reader, lines):
    taps = dict(l.split("=", 1) for l in (HERE / f"{reader}.taps").read_text().splitlines() if "=" in l and not l.startswith("#"))
    out = ["ready"] + START[reader]
    for line in lines:
        line = line.split("#")[0].strip()
        if line:
            out += [taps[w[1:]] if w.startswith("@") else w for w in line.split()]
    return out


def differs(shot, ref, out):
    """None if the pictures match, else a short description (and a cropped side-by-side picture if PIL is there)."""
    if shot.read_bytes() == ref.read_bytes():
        return None
    try:
        from PIL import Image, ImageChops
    except ImportError:
        return "differs (no PIL for details)"
    a, b = Image.open(ref).convert("L"), Image.open(shot).convert("L")
    if a.size != b.size:
        return f"size {a.size} -> {b.size}"
    box = ImageChops.difference(a, b).getbbox()
    if not box:
        return None
    box = (max(box[0] - 8, 0), max(box[1] - 8, 0), min(box[2] + 8, a.width), min(box[3] + 8, a.height))
    w, h = box[2] - box[0], box[3] - box[1]
    side = Image.new("L", (w * 2 + 6, h), 128)
    side.paste(a.crop(box), (0, 0))
    side.paste(b.crop(box), (w + 6, 0))
    side.save(out)
    return f"differs in box {box} -> {out} (left = approved, right = now)"


def run(reader, name, steps, bless):
    build, machine, extra = READERS[reader]
    out = WORK / reader / name
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    (out / "steps.txt").write_text("\n".join(steps) + "\n")
    shutil.copyfile(card(), out / "card.img")  # own copy: eink-qemu locks a card while it reads it
    if reader == "x3":
        # eink-qemu stretches key presses (60 ms asked was read as up to 460 ms by the reader's own
        # clock), so a quick OK could count as a 450 ms hold. The test card asks for the 1 s hold.
        (out / "crossink-settings.json").write_text('{"wordSelectHold": 3}')
        put = sh(QEMU, "sd", "put", out / "card.img", out / "crossink-settings.json", "--to", "/.crosspoint")
        if put.returncode:
            return True, f"FAIL {reader}/{name}: card settings: {put.stderr.strip()[-200:]}"
    saved = os.environ.get("VARAGH_EMU_FIRMWARE")  # a saved firmware.bin, to test while another build runs
    firmware = [saved, "--partitions", REPO / "partitions.csv"] if saved else [REPO / ".pio/build" / build]
    extra = [*extra, *os.environ.get("VARAGH_EMU_EXTRA", "").split()]  # e.g. "--input-quiet 0 --timeout 120"
    r = sh(QEMU, "run", *firmware, "--machine", machine, *extra, "--sd", out / "card.img", "--sd-in-place",
           "--turbo", "--quiet", "--out", out / "run", "--script", out / "steps.txt")
    (out / "card.img").unlink(missing_ok=True)  # 2 GB per run otherwise
    problems, notes = [], []
    records = [json.loads(l) for l in (out / "run/run.jsonl").read_text(errors="replace").splitlines() if l.startswith("{")] \
        if (out / "run/run.jsonl").exists() else []
    for rec in records:
        if rec.get("ok") is False:
            before = " ".join(steps[max(rec.get("i", 0) - 5, 0):rec.get("i", 0)])
            problems.append(f"step {rec.get('i')} `{rec.get('text')}`: {rec.get('error')} (after: {before})")
    if r.returncode and not problems:
        problems.append(f"emulator exit {r.returncode}: {(r.stderr or r.stdout).strip()[-200:]}")
    log = (out / "run/log.txt").read_text(errors="replace") if (out / "run/log.txt").exists() else ""
    bad = [l.strip()[:140] for l in log.splitlines() if ERROR_LINES.search(l)]
    if bad:
        problems.append(f"{len(bad)} error line(s) in the log, first: {bad[0]}")
    shots = sorted((out / "run/shots").glob("*.png")) if (out / "run/shots").exists() else []
    for shot in shots:
        ref = HERE / "ref" / reader / name / shot.name
        if bless and not problems:
            ref.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(shot, ref)
        elif not ref.exists():
            notes.append(f"new picture, look once then --bless: {shot}")
        else:
            d = differs(shot, ref, out / f"diff-{shot.name}")
            if d:
                problems.append(f"{shot.stem} {d}")
    word = "FAIL" if problems else ("BLESSED" if bless else ("NEW " if notes else "PASS"))
    return bool(problems), "\n".join([f"{word} {reader}/{name} ({len(shots)} pictures)"] + [f"  - {p}" for p in problems + notes])


def sheet(reader, shots):
    """All new pictures on one small sheet, so approving them means looking at one picture instead of many."""
    try:
        from PIL import Image, ImageDraw
    except ImportError:
        return
    if not shots:
        return
    thumbs = [Image.open(s).convert("L") for s in shots]
    w, h = max(t.width for t in thumbs) // 3, max(t.height for t in thumbs) // 3
    cols = min(len(thumbs), 6)
    out = Image.new("L", (cols * (w + 4), -(-len(thumbs) // cols) * (h + 16)), 255)
    for i, (s, t) in enumerate(zip(shots, thumbs)):
        x, y = (i % cols) * (w + 4), (i // cols) * (h + 16)
        out.paste(t.resize((w, h)), (x, y + 14))
        ImageDraw.Draw(out).text((x + 2, y + 1), f"{s.parents[2].name}/{s.stem}", fill=0)
    out.save(WORK / reader / "new-pictures.png")
    print(f"all new pictures on one sheet: {WORK / reader / 'new-pictures.png'}")


def explore_steps(reader, count, seed):
    rng = random.Random(seed)
    steps = []
    for i in range(count):
        if reader == "x3":
            steps.append("press:" + rng.choice(["confirm"] * 4 + ["down"] * 3 + ["up", "left", "right", "back", "back"]))
        else:
            roll = rng.random()
            steps.append("press:home" if roll < 0.08 else f"swipe:{rng.choice(['left', 'right', 'up', 'down'])}" if roll < 0.2
                         else f"touch:{rng.randint(3, 97)}%,{rng.randint(3, 97)}%" + (":900" if roll > 0.9 else ""))
        steps.append("wait:2")
        if i % 25 == 24:
            steps.append(f"shot:step{i + 1}")
    return steps


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("reader", choices=READERS)
    p.add_argument("scenarios", nargs="*")
    p.add_argument("--bless", action="store_true")
    p.add_argument("--explore", type=int, metavar="N")
    p.add_argument("--seed", type=int, default=1)
    p.add_argument("--jobs", type=int, default=3)
    a = p.parse_args()
    card()  # before the workers start
    if a.explore:
        jobs = [(f"explore-seed{a.seed}", ["ready"] + explore_steps(a.reader, a.explore, a.seed))]
    else:
        files = sorted((HERE / "scenarios" / a.reader).glob("*.steps"))
        jobs = [(f.stem, expand(a.reader, f.read_text().splitlines())) for f in files if not a.scenarios or f.stem in a.scenarios]
        if not jobs:
            sys.exit(f"no scenarios for {a.reader}")
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as pool:
        results = list(pool.map(lambda j: run(a.reader, j[0], j[1], a.bless and not a.explore), jobs))
    print("\n".join(text for _, text in results))
    sheet(a.reader, [Path(m) for _, text in results for m in re.findall(r"--bless: (.*)", text)])
    sys.exit(1 if any(failed for failed, _ in results) else 0)


if __name__ == "__main__":
    main()
