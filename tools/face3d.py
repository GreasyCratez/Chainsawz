"""Chainsawz's PEDAL page as a stomp3d scene: the black two-level pedal with its rubber treadle, and beside it our control
deck (pine-tar brown, four Q-Link columns, the tone-curve screen and a short guide). make_skin.py --scene exports it,
tools/stomp3d/bake.py bakes it into tools/chassis/. The name's lettering and the beaver are drawn here.
MIT, (c) 2026 GreasyCratez.
"""
import math
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
import stomp3d  # noqa: E402
import gc_mark  # noqa: E402
import skin  # noqa: E402

SEMI = os.path.join(HERE, "fonts", "BarlowSemiCondensed-SemiBold.ttf")   # OFL (Barlow)
K = stomp3d.K

HEAD = (48, 10, 308, 204)
BODY = (26, 180, 352, 408)
PAD = (34, 338, 336, 228)
SCREW = (176, 578, 52, 38)
DECK = (400, 8, 854, 612)
SCREEN = (926, 72, 308, 262)                   # x, y, w, h
CARD = (926, 352, 308, 246)

COLS = (472, 590, 708, 826)
ROWS = (118, 250, 382, 514)
NAME_DY, WIN_DY, WIN_W, WIN_H = 45, 72, 100, 27
KNOB, PEDAL_KNOB = 64, 66

# face positions, page pixels (measured off the front photo, scale about 1.53)
PEDAL_KNOBS = {"Level": (86, 86), "Low": (163, 86), "High": (241, 86), "Dist": (318, 86)}
LED_AT = (202, 44)

# the screen: two curve windows on one log frequency axis
F_LO, F_HI, F_SPLIT = 40.0, 6000.0, 300.0
PLOT = (SCREEN[0] + 10, SCREEN[1] + 36, SCREEN[2] - 20, SCREEN[3] - 70)    # x, y, w, h
SPLIT_W = int(round(PLOT[2] * math.log(F_SPLIT / F_LO) / math.log(F_HI / F_LO)))
DB_TOP, DB_BOT = 24.0, -24.0

ORANGE = (226, 128, 50)          # the silkscreen, softened
ORANGE_DIM = (196, 118, 62)
BLACK, BLACK_LO = (34, 32, 32), (24, 23, 23)
RUBBER = (30, 30, 31)
TAR, TAR_LO = (50, 36, 27), (37, 26, 19)
CREAM = (234, 218, 196)
DIM = (188, 162, 136)


def rr(d, r, rad, inset=0, **kw):
    x, y, w, h = r
    d.rounded_rectangle([x + inset, y + inset, x + w - inset, y + h - inset], radius=max(1, rad - inset), **kw)


def fx_of(f):
    return PLOT[0] + PLOT[2] * math.log(f / F_LO) / math.log(F_HI / F_LO)


def fy_of(db):
    return PLOT[1] + (DB_TOP - db) / (DB_TOP - DB_BOT) * PLOT[3]


# ------------------------------------------------------------------------------------------------------------------
# The name in our own rounded letters: paths on a grid (x-height top 56, baseline 130), one stroke width
# ------------------------------------------------------------------------------------------------------------------
LETTERS = {   # advance width, [(points, corner radius)]
    "C": (82, [([(80, 16), (10, 16), (10, 130), (80, 130)], 40)]),
    "h": (76, [([(10, 14), (10, 130)], 0), ([(10, 58), (68, 58), (68, 130)], 28)]),
    "a": (76, [([(14, 58), (68, 58), (68, 130), (10, 130), (10, 94), (68, 94)], 22)]),
    "i": (24, [([(12, 60), (12, 130)], 0), ([(12, 22), (12, 24)], 0)]),
    "n": (76, [([(10, 130), (10, 58), (68, 58), (68, 130)], 28)]),
    "s": (74, [([(66, 58), (10, 58), (10, 94), (64, 94), (64, 130), (8, 130)], 18)]),
    "w": (106, [([(10, 58), (10, 130), (54, 130), (54, 74)], 24), ([(54, 130), (98, 130), (98, 58)], 24)]),
    "z": (72, [([(10, 58), (64, 58), (10, 130), (66, 130)], 9)]),
}
WORD = "Chainsawz"
STROKE, GAP = 17.0, 12.0


def rounded_path(points, r):
    out = [points[0]]
    for i in range(1, len(points) - 1):
        a, b, c = points[i - 1], points[i], points[i + 1]
        def toward(p, q):
            d = math.hypot(q[0] - p[0], q[1] - p[1])
            t = min(r, d / 2) / d
            return (p[0] + (q[0] - p[0]) * t, p[1] + (q[1] - p[1]) * t)
        p0, p1 = toward(b, a), toward(b, c)
        out += [((1 - t) ** 2 * p0[0] + 2 * (1 - t) * t * b[0] + t * t * p1[0],
                 (1 - t) ** 2 * p0[1] + 2 * (1 - t) * t * b[1] + t * t * p1[1]) for t in (k / 12 for k in range(13))]
    return out + [points[-1]]


def wordmark(pr, cx, cy, width, colour):
    total = sum(LETTERS[c][0] for c in WORD) + GAP * (len(WORD) - 1)
    s = width / total
    x = cx - width / 2
    y = cy - 73 * s
    for c in WORD:
        w, paths = LETTERS[c]
        for pts, r in paths:
            line = [(x + px * s, y + py * s) for px, py in rounded_path(pts, r)]
            pr.d.line(line, fill=colour + (255,), width=STROKE * s)
        x += (w + GAP) * s
    pr.note(WORD, (cx - width / 2, y + 8 * s, cx + width / 2, y + 140 * s), 60, colour, wide=True)


# ------------------------------------------------------------------------------------------------------------------
# The beaver (our mascot, for the BENT board): sitting side-on, two big teeth, a flat cross-hatched tail
# ------------------------------------------------------------------------------------------------------------------
def beaver(w=128, h=96):
    S = K * w / 128.0
    m = Image.new("L", (int(128 * S), int(96 * S)), 0)
    d = ImageDraw.Draw(m)
    E = lambda x0, y0, x1, y1, f=255: d.ellipse([x0 * S, y0 * S, x1 * S, y1 * S], fill=f)  # noqa: E731
    G = lambda pts, f=255: d.polygon([(x * S, y * S) for x, y in pts], fill=f)  # noqa: E731
    L = lambda pts, wd, f=0: d.line([(x * S, y * S) for x, y in pts], fill=f, width=max(1, int(wd * S)), joint="curve")  # noqa: E731
    E(72, 60, 127, 90)                                       # the paddle tail
    for k in range(-3, 6):
        L([(80 + k * 9, 62), (96 + k * 9, 88)], 1.6)
        L([(96 + k * 9, 62), (80 + k * 9, 88)], 1.6)
    E(30, 34, 92, 92)                                        # the haunches
    E(14, 8, 62, 52)                                         # head
    E(20, 4, 34, 18)                                         # ears
    E(46, 5, 60, 19)
    E(24, 8, 30, 14, 0)
    G([(20, 40), (58, 40), (64, 70), (48, 90), (30, 86)])    # chest
    E(30, 62, 46, 74, 0)                                     # paws holding in front
    E(32, 64, 44, 72)
    E(25, 22, 32, 30, 0)                                     # eyes
    E(46, 22, 53, 30, 0)
    E(27, 24, 30, 27)
    E(48, 24, 51, 27)
    E(31, 32, 47, 43, 0)                                     # muzzle and nose
    E(34, 33, 44, 39)
    G([(32, 43), (38.5, 43), (38.5, 56), (32, 55)], 0)       # two big front teeth
    G([(40, 43), (46.5, 43), (46.5, 55), (40, 56)], 0)
    G([(33, 44), (37.6, 44), (37.6, 54.5), (33, 54)])
    G([(41, 44), (45.6, 44), (45.6, 54), (41, 54.5)])
    L([(54, 50), (66, 60), (68, 80)], 2.2)                   # thigh crease
    for a in ([(14, 34), (24, 37)], [(14, 42), (24, 40)], [(64, 34), (54, 37)], [(64, 42), (54, 40)]):   # whiskers
        L(a, 1.3, 255)
    E(34, 86, 58, 95)                                        # feet
    E(60, 85, 84, 94)
    im = Image.new("RGBA", m.size, (226, 128, 50, 0))
    im.putalpha(m)
    return im


def arrow(d, x, y, col):
    """A left-pointing arrow, tip at x."""
    d.polygon([(x, y), (x + 11, y - 9), (x + 11, y - 4), (x + 24, y - 4), (x + 24, y + 4), (x + 11, y + 4), (x + 11, y + 9)], fill=col + (255,))


def pedal(pr):
    d = pr.d
    pr.text((LED_AT[0], 24), "CHECK", SEMI, 17.6, ORANGE, track=1.2)
    for x in (86, 163, 241, 318):                               # two dots under each knob, as on the face
        for dx in (-22, 22):
            d.ellipse([x + dx - 3, 124, x + dx + 3, 130], fill=ORANGE + (255,))
    pr.text((86, 148), "LEVEL", SEMI, 20, ORANGE, track=.6)
    pr.text((137, 148), "L", SEMI, 19, ORANGE)
    pr.text((202, 148), "COLOR MIX", SEMI, 17.6, ORANGE, track=.4)
    pr.text((267, 148), "H", SEMI, 19, ORANGE)
    pr.text((320, 148), "DIST.", SEMI, 20, ORANGE, track=.6)
    d.line([(134, 160), (134, 167), (270, 167), (270, 160)], fill=ORANGE + (255,), width=2.6)
    arrow(d, 44, 214, ORANGE)
    pr.text((74, 214), "OUTPUT", SEMI, 21, ORANGE, track=.8, anchor="lm")
    pr.text((330, 214), "INPUT", SEMI, 21, ORANGE, track=.8, anchor="rm")
    arrow(d, 336, 214, ORANGE)
    wordmark(pr, 202, 284, 298, ORANGE)
    # the treadle: our mark pressed into the rubber, and the grip ribs along its foot
    mx, my = 202, 430
    pr.mark(gc_mark, mx, my, 226, (136, 132, 130))
    m = Image.new("L", (stomp3d.W * K, stomp3d.HT * K), 0)
    g = gc_mark.mask(226 * K)
    m.paste(g, (int(mx * K - g.width / 2), int(my * K - g.height / 2)))
    pr.raise_mask(m, 80)
    rr(d, PAD, 18, 10, outline=(58, 56, 56, 255), width=2.2)
    # thumbscrew ridges
    x, y, w, h = SCREW
    for i in range(7):
        xx = x + 8 + i * (w - 16) / 6
        d.line([(xx, y + 16), (xx, y + h - 5)], fill=(8, 8, 8, 255), width=2.6)


def deck(pr, widgets):
    d = pr.d
    rr(d, DECK, 20, 9, outline=(150, 98, 60, 255), width=1.2)
    for x, t in zip(COLS, ("PLAY", "GRIND", "SHAPE", "MORE")):
        pr.text((x, 40), t, SEMI, 19, ORANGE, track=3.0)
        d.line([(x - 50, 40), (x - 38, 40)], fill=ORANGE_DIM, width=1.0)
        d.line([(x + 38, 40), (x + 50, 40)], fill=ORANGE_DIM, width=1.0)
    d.line([(898, 28), (898, 600)], fill=(112, 80, 56), width=1.4)
    pr.text((1080, 27), "CONTROL DECK  (ours)", SEMI, 19, CREAM, track=1.6)
    pr.text((1080, 48), "tone curve: Low and High", SEMI, 17.6, DIM, track=.4)
    for w in widgets:
        if w.get("name"):
            pr.text((w["cx"], w["cy"] + NAME_DY + w.get("name_dy", 0)), w["name"], SEMI, 19, CREAM, track=1.0)
    lv = next(w for w in widgets if w["param"] == "Mode" and w["kind"] == "lever")
    pr.text((lv["cx"] - 30, lv["cy"] + 28), "'83", SEMI, 17.6, DIM, track=.2)
    pr.text((lv["cx"] + 24, lv["cy"] + 28), "Custom", SEMI, 17.6, DIM, track=.2)
    # the screen: grid and frequency names are printed, the two curves are live
    x, y, w, h = SCREEN
    d.rounded_rectangle([x, y, x + w, y + h], radius=8, fill=(18, 14, 11, 255))
    for f in (87, 300, 1000, 4000):
        d.line([(fx_of(f), PLOT[1]), (fx_of(f), PLOT[1] + PLOT[3])], fill=(70, 54, 40), width=1.2)
    for db in (20, 0, -20):
        d.line([(PLOT[0], fy_of(db)), (PLOT[0] + PLOT[2], fy_of(db))], fill=(104, 80, 56) if db == 0 else (56, 42, 32), width=1.2)
    for f, t in ((87, "87"), (300, "300"), (1000, "1k"), (4000, "4k")):
        pr.text((fx_of(f), y + h - 17), t, SEMI, 18, (196, 166, 136), track=.4)
    pr.text((fx_of(110), y + 18), "LOW", SEMI, 19, ORANGE, track=2.0)
    pr.text((fx_of(1150), y + 18), "HIGH", SEMI, 19, ORANGE, track=2.0)
    # the guide card
    cx, cy, cw, ch = CARD
    rr(d, CARD, 8, 5, outline=(110, 70, 40, 255), width=1.4)
    rows = (("DIMED", "Low, High, Dist on full"), ("SUB", "clean lows for 808s"), ("RIP", "germanium gaps"),
            ("TIGHT", "trims bass going in"), ("GATE", "hushes the hiss"), ("AIR", "tames the fizz"))
    for i, (k, what) in enumerate(rows):
        ry = cy + 28 + i * 38
        pr.text((cx + 16, ry), k, SEMI, 20, (96, 34, 0), track=.6, anchor="lm")
        pr.text((cx + 90, ry), what, SEMI, 19, (30, 20, 14), track=.3, anchor="lm")
        if i:
            d.line([(cx + 16, ry - 19), (cx + cw - 16, ry - 19)], fill=(170, 146, 120), width=1.0)


def build(widgets):
    """widgets = make_skin.page_widgets(): every live control in flat positions."""
    face = dict(shape="dome", height=.46, skirt=(12, 11, 11), cap_color=(206, 108, 42), cap=.68, rough=.34, coat=.5, collar=True)
    small = dict(shape="dome", height=.34, skirt=(16, 13, 12), cap_color=(24, 18, 15), cap=.78, rough=.30, coat=.6, collar=True)
    scr = lambda r: [[r[0] + 15, r[1] + 15], [r[0] + r[2] - 15, r[1] + 15], [r[0] + 15, r[1] + r[3] - 15],  # noqa: E731
                     [r[0] + r[2] - 15, r[1] + r[3] - 15]]
    sc = stomp3d.Scene(
        slabs=[dict(id="card", rect=list(CARD), height=.49, radius=9, color=(222, 204, 178), color2=(208, 188, 160), finish="satin", bevel=.022),
               dict(id="pad", rect=list(PAD), height=1.20, radius=20, color=RUBBER, color2=(22, 22, 23), finish="hammer", bevel=.07,
                    finish_opts=dict(rough=.56, coat=0.05, spec=.3, bump=.12, scale=90), ink_glow=.10),
               dict(id="screw", rect=list(SCREW), height=.55, radius=8, color=(36, 35, 35), color2=(24, 23, 23), finish="satin", bevel=.05),
               dict(id="body", rect=list(BODY), height=.92, radius=16, color=BLACK, color2=BLACK_LO, finish="satin", bevel=.085,
                    jacks=[[-1, 262], [1, 262]]),
               dict(id="head", rect=list(HEAD), height=.72, radius=16, color=BLACK, color2=BLACK_LO, finish="satin", bevel=.075),
               dict(id="deck", rect=list(DECK), height=.42, radius=22, color=TAR, color2=TAR_LO, finish="satin", bevel=.09,
                    screws=scr(DECK))],
        styles={"face": face, "deck": small})
    pr = sc.print
    pedal(pr)
    deck(pr, widgets)
    sc.screen(SCREEN[0] + SCREEN[2] / 2, SCREEN[1] + SCREEN[3] / 2, SCREEN[2], SCREEN[3], (18, 14, 11), bezel=7)
    sc.live("low curve", PLOT[0], PLOT[1], SPLIT_W, PLOT[3])
    sc.live("high curve", PLOT[0] + SPLIT_W, PLOT[1], PLOT[2] - SPLIT_W, PLOT[3])
    skin.scene(sc, [w for w in widgets if w["kind"] != "curve"], SEMI, window=(18, 12, 9), rim=(150, 98, 60), key=(78, 60, 48))
    return sc
