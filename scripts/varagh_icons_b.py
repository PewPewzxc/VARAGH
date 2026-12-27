"""The set B drawings chosen 2026-12-14, in real pixels on a 32 px grid.

generate_varagh_icons.py draws them through its pixel-snapping Pen (at 32 and 24 px).
"""
import math

W = 3  # line width in pixels


class B:
    """The primitives the drawings below use, mapped onto the generator's 24-unit Pen."""

    def __init__(self, pen):
        self.pen = pen

    def L(self, *pts, ink=255, w=W):
        self.pen.line(*[(x * 0.75, y * 0.75) for x, y in pts], sw=w / 1.4, ink=ink)  # sw 2 = the standard line

    def Z(self, *pts, fill=False, ink=255):
        if fill:
            self.pen.poly(*[(x * 0.75, y * 0.75) for x, y in pts], ink=ink)
        self.L(*pts, pts[0], pts[1], ink=ink)

    def R(self, x0, y0, x1, y1, r=2, fill=False, ink=255):
        self.pen.rrect(x0 * 0.75, y0 * 0.75, x1 * 0.75, y1 * 0.75, r * 0.75, fill=fill, ink=ink)

    def C(self, cx, cy, r, fill=False, ink=255):
        self.pen.circle(cx * 0.75, cy * 0.75, r * 0.75, fill=fill, ink=ink)

    def A(self, cx, cy, r, a0, a1, ink=255):
        self.L(*[(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / 40)),
                  cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / 40))) for i in range(41)], ink=ink)

    def half(self, x0, y0, x1, y1, a0, a1, ink=255):
        self.pen.d.pieslice([*self.pen.p(x0 * 0.75, y0 * 0.75), *self.pen.p(x1 * 0.75, y1 * 0.75)], a0, a1, fill=ink)


def home(p, f):
    if f:
        p.Z((4.5, 15.5), (16, 5), (27.5, 15.5), (24.5, 15.5), (24.5, 26.5), (7.5, 26.5), (7.5, 15.5), fill=True)
    p.L((4.5, 15.5), (16, 5.5), (27.5, 15.5))
    p.L((7.5, 14), (7.5, 26.5), (24.5, 26.5), (24.5, 14))
    p.L((13.5, 26), (13.5, 19.5), (18.5, 19.5), (18.5, 26), ink=0 if f else 255)


def files(p, f):
    p.Z((5.5, 7.5), (12.5, 7.5), (15.5, 11.5), (26.5, 11.5), (26.5, 25.5), (5.5, 25.5), fill=f)


def library(p, f):
    p.R(5.5, 6.5, 10.5, 25.5, 1, f)
    p.R(14.5, 9.5, 18.5, 25.5, 1, f)
    p.L((23.5, 8.5), (27, 25), w=4)


def highlight(p, f):
    p.Z((19.5, 4.5), (27, 12), (16, 23), (8.5, 15.5), fill=f)
    p.L((8.5, 15.5), (6.5, 22), (9.5, 25), (16, 23))
    p.L((17, 27.5), (27, 27.5))


def bookmark(p, f):
    p.Z((8.5, 5.5), (23.5, 5.5), (23.5, 26.5), (16, 20.5), (8.5, 26.5), fill=f)


def apps(p, f):
    for x in (5.5, 19.5):
        for y in (5.5, 19.5):
            p.R(x, y, x + 7, y + 7, 2, f)


def transfer(p, f):
    p.L((10.5, 26), (10.5, 7))
    p.L((5.5, 12), (10.5, 6.5), (15.5, 12))
    p.L((21.5, 6), (21.5, 25))
    p.L((16.5, 20), (21.5, 25.5), (26.5, 20))


def settings(p, f):
    for i in range(8):
        a = math.radians(i * 45)
        p.L((16 + 9 * math.cos(a), 16 + 9 * math.sin(a)), (16 + 11.5 * math.cos(a), 16 + 11.5 * math.sin(a)), w=4.5)
    p.C(16, 16, 8, f)
    p.C(16, 16, 2.5, ink=0 if f else 255)


def search(p, f):
    p.C(14, 14, 8, f)
    p.L((20.5, 20.5), (26, 26), w=3.5)


def back(p, f):
    p.L((20, 6.5), (10.5, 16), (20, 25.5))


def sort(p, f):
    p.L((5.5, 8.5), (17.5, 8.5))
    p.L((5.5, 16.5), (14.5, 16.5))
    p.L((5.5, 24.5), (11.5, 24.5))
    p.L((23.5, 7), (23.5, 25))
    p.L((19.5, 21), (23.5, 25.5), (27.5, 21))


def wifi(p, f):
    for r in (6, 12, 18):
        p.A(16, 25, r, 227, 313)
    p.C(16, 25, 0.8, True)


def light(p, f):
    p.C(16, 16, 4.5, f)
    for i in range(8):
        a = math.radians(i * 45)
        p.L((16 + 9.5 * math.cos(a), 16 + 9.5 * math.sin(a)), (16 + 13 * math.cos(a), 16 + 13 * math.sin(a)), w=2.5)


def dark(p, f):
    p.C(16, 16, 10.5, f)
    p.half(5.5, 5.5, 26.5, 26.5, 90, 270)
    if f:
        p.half(9, 9, 23, 23, 270, 90, ink=0)


def lock(p, f):
    p.A(16, 11, 5.5, 180, 360)
    p.L((10.5, 11), (10.5, 14))
    p.L((21.5, 11), (21.5, 14))
    p.R(7.5, 14.5, 24.5, 26.5, 3, f)
    p.L((16, 19), (16, 22), ink=0 if f else 255)


def sync(p, f):
    p.A(16, 16, 9.5, 195, 320)
    p.L((23.5, 4.5), (23.5, 10.5), (17.5, 10.5))
    p.A(16, 16, 9.5, 15, 140)
    p.L((8.5, 27.5), (8.5, 21.5), (14.5, 21.5))


def power(p, f):
    p.A(16, 17, 10, 305, 595)
    p.L((16, 5.5), (16, 15))


def book(p, f):
    p.R(7.5, 5.5, 24.5, 26.5, 3, f)
    p.L((8, 21.5), (24, 21.5), ink=0 if f else 255)


def dictionary(p, f):
    p.R(6.5, 4.5, 25.5, 27.5, 3, f)
    ink = 0 if f else 255
    p.L((11.5, 21), (16, 10), (20.5, 21), ink=ink)
    p.L((13.5, 17.5), (18.5, 17.5), ink=ink, w=2)


def trash(p, f):
    p.L((5.5, 8.5), (26.5, 8.5))
    p.L((12.5, 8), (12.5, 5.5), (19.5, 5.5), (19.5, 8))
    p.Z((8.5, 9), (23.5, 9), (22.5, 26.5), (9.5, 26.5), fill=f)
    for x in (13.5, 18.5):
        p.L((x, 14), (x, 21), ink=0 if f else 255, w=2)


def stats(p, f):
    for x, top in ((5.5, 18.5), (14.5, 6.5), (23.5, 12.5)):
        p.R(x, top, x + 3, 26.5, 1, f)


def clock(p, f):
    p.C(16, 16, 11, f)
    p.L((16, 10), (16, 16), (20.5, 18.5), ink=0 if f else 255)



def rename(p, f):
    p.Z((20.5, 6.5), (25.5, 11.5), (12, 25), (6, 26), (7, 20), fill=f)
    p.L((17.5, 9.5), (22.5, 14.5), ink=0 if f else 255)


def check(p, f):
    p.C(16, 16, 11, f)
    p.L((10.5, 16.5), (14.5, 20.5), (21.5, 12), ink=0 if f else 255)


def picture(p, f):
    p.R(5.5, 6.5, 26.5, 25.5, 2)
    p.C(11.5, 12, 2, True)
    p.L((6, 22), (13, 16), (18, 20), (21, 17.5), (26, 21.5))


def drawing(fn):
    """A generator-style drawing function for one of the above."""
    return lambda pen, filled: fn(B(pen), filled)


SYMBOLS = {name: drawing(fn) for name, fn in {
    "folder": files, "landmark": library, "lyra_library": library, "library": library, "bookmark": bookmark,
    "apps": apps, "transfer": transfer, "lyra_transfer": transfer, "lyra_settings": settings, "cog": settings,
    "gear": settings, "search": search, "back": back, "wifi": wifi, "sun": light, "contrast": dark,
    "lock": lock, "tabler_lock": lock, "sync": sync, "power": power, "book": book, "dictionary": dictionary,
    "trash": trash, "stats": stats, "reading_stats": stats, "history": clock, "home": home, "highlight": highlight,
    "rename": rename, "check": check, "picture": picture,
}.items()}
