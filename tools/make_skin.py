#!/usr/bin/env python3
"""Chainsawz skin: writes Plugin Skins (TUI.json, Q-Links.json, every PNG) from code, plus screen previews.

The PEDAL page is one 3D scene (tools/face3d.py on the stomp3d kit, tools/stomp3d/README.md): the black treadle pedal and
our control deck beside it. The bake is checked in (tools/chassis/), so this script needs only Pillow and numpy.

Two tabs: PEDAL (fnKeyIndex 0) and BENT (fnKeyIndex 1, tools/bent_board.py + tools/bent_spec.py).

Usage:  make_skin.py <build/params.json> <out skins dir> [--preview <dir>] [--scene <dir>] [--marker-font ...]
"""
import argparse
import cmath
import json
import math
import os
import shutil
import sys

from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.environ.get("MPC_SDK") or os.path.join(HERE, "..", "..", ".."), "tools"))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "stomp3d"))
from gen_ui import (Obj, obj, dump_json, entry, component_definition,  # noqa: E402
                    knob_overlay_data, menu_overlay_data, overlay_component)
import bent_board  # noqa: E402  the BENT page, shared look across the GreasyCratez family
import bent_spec   # noqa: E402
import face3d      # noqa: E402  the PEDAL page as a 3D scene
import stomp3d     # noqa: E402
import skin        # noqa: E402  (tools/stomp3d/skin.py)

CHASSIS = os.path.join(HERE, "chassis")
SEMI = face3d.SEMI
VALUE = (255, 222, 190)
LIT = (255, 66, 40)

# ------------------------------------------------------------------------------------------------------------------
# Parameters: a mirror of src/saw_params.h (checked against build/params.json)
# ------------------------------------------------------------------------------------------------------------------
PARAMS = ["Out Trim", "Level", "Low", "High", "Dist", "Engage", "Dimed", "Mode", "Rip", "Tight", "Gate", "Sub Blend",
          "Sub Freq", "High Freq", "Air", "Howl", "Rectify", "Sag", "Gyro", "2 Stroke", "Cold Jt", "Clip", "Bend"]
P = {n: i for i, n in enumerate(PARAMS)}
CHOICES = {"Mode": ["'83", "Custom"], "Clip": ["Si", "LED", "Ge"]}
BOOLS = ["Engage", "Dimed", "Bend"]


def H(name):
    return "Parameter %d" % P[name]


DECK_COLS = [["Dist", "Low", "High", "Level"], ["Rip", "Tight", "Gate", "Sub Blend"], ["Dimed", "Mode", "Air", "High Freq"],
             ["Sub Freq", "Out Trim", "Engage"]]
NAMES = {"Dist": "DIST", "Low": "LOW", "High": "HIGH", "Level": "LEVEL", "Rip": "RIP", "Tight": "TIGHT", "Gate": "GATE",
         "Sub Blend": "SUB BLEND", "Mode": "MODE", "Air": "AIR / FIZZ", "High Freq": "HIGH FREQ", "Sub Freq": "SUB FREQ",
         "Out Trim": "OUT TRIM"}
DEMO_TEXT = {"Dist": "2:48", "Low": "+9 dB", "High": "+9 dB", "Level": "12:00", "Rip": "40 %", "Tight": "33 Hz", "Gate": "-58 dB",
             "Sub Blend": "Off", "Air": "7.0 kHz", "High Freq": "0.96 kHz", "Sub Freq": "130 Hz", "Out Trim": "+0.0 dB"}
NORM = {"Dist": .78, "Low": .72, "High": .72, "Level": .5, "Rip": .4, "Tight": .15, "Gate": .3, "Sub Blend": 0.0, "Air": .6,
        "High Freq": .5, "Sub Freq": .32, "Out Trim": 24.0 / 36.0, "Engage": 1.0, "Dimed": 0.0, "Mode": 0.0}
CURVE_N = 21


# ------------------------------------------------------------------------------------------------------------------
# The tone-curve screen: the same band-pass sums the plugin solves (src/saw_engine.h, Gyrator), worked out by phasors
# ------------------------------------------------------------------------------------------------------------------
def eq_db(which, knob, f):
    g = 10 ** ((knob * 100 - 50) * 0.4 / 20)
    bands = [(87.0, 3.7)] if which == 0 else [(958.0, 3.4), (1278.0, 3.7)]
    bp = 0j
    for f0, q in bands:
        s = 1j * f / f0
        bp += (s / q) / (s * s + s / q + 1)
    h = 1 + (g - 1) * bp if g >= 1 else 1 / (1 + (1 / g - 1) * bp)
    return 20 * math.log10(abs(h) + 1e-12)


def curve_strip(which):
    """CURVE_N transparent frames of one window: the response at each knob position."""
    S = 4
    px, py, pw, ph = face3d.PLOT
    x0, w = (px, face3d.SPLIT_W) if which == 0 else (px + face3d.SPLIT_W, pw - face3d.SPLIT_W)
    strip = Image.new("RGBA", (w, ph * CURVE_N))
    span = math.log(face3d.F_HI / face3d.F_LO)
    for k in range(CURVE_N):
        im = Image.new("RGBA", (w * S, ph * S), (240, 150, 60, 0))
        d = ImageDraw.Draw(im)
        pts = []
        for i in range(0, w * 2 + 1):
            x = i / 2.0
            f = face3d.F_LO * math.exp(span * (x0 + x - px) / pw)
            db = max(face3d.DB_BOT, min(face3d.DB_TOP, eq_db(which, k / (CURVE_N - 1), f)))
            pts.append((x * S, (face3d.fy_of(db) - py) * S))
        zero = (face3d.fy_of(0) - py) * S
        d.polygon(pts + [(w * S, zero), (0, zero)], fill=(226, 118, 40, 92))
        d.line(pts, fill=(255, 176, 92, 255), width=3 * S, joint="curve")
        strip.paste(im.resize((w, ph), Image.LANCZOS), (0, k * ph))
    return strip


# ------------------------------------------------------------------------------------------------------------------
# Layout table
# ------------------------------------------------------------------------------------------------------------------
def words(off, on):
    def draw(d, cx, cy, s, lit):
        f = ImageFont.truetype(SEMI, int(20 * s))
        d.text((cx, cy), on if lit else off, font=f, fill=(255, 240, 222, 255) if lit else (214, 190, 168, 255), anchor="mm")
    return draw


def page_widgets():
    wg = []
    for p, (x, y) in face3d.PEDAL_KNOBS.items():
        wg.append(dict(kind="knob", param=p, id=p + " pedal", cx=x, cy=y, size=face3d.PEDAL_KNOB, style="face", wy=None, value=None))
    x, y = face3d.LED_AT
    wg.append(dict(kind="led", param="Engage", id="Engage jewel", cx=x, cy=y, colors=[LIT], r=7.0, strip="led_jewel.png", frames=2))
    for c, col in enumerate(DECK_COLS):
        for r, p in enumerate(col):
            x, y = face3d.COLS[c], face3d.ROWS[r]
            win = dict(wy=y + face3d.WIN_DY, ww=face3d.WIN_W, wh=face3d.WIN_H)
            if p in ("Engage", "Dimed"):
                wg.append(dict(kind="button", param=p, deck=c + 1, cx=x, cy=y + 14, w=100, h=68, pad=8, pad_y=8, radius=10,
                               draw=words("ENGAGE", "ENGAGED") if p == "Engage" else words("DIMED", "DIMED"),
                               lit=(190, 82, 16), glow=.22, on=p.lower() + "_on.png", off=p.lower() + "_off.png"))
            elif p == "Mode":
                wg.append(dict(kind="lever", param=p, deck=c + 1, name=NAMES[p], cx=x, cy=y + 4, name_dy=12, pos=(-1, 1), s=.86))
            else:
                wg.append(dict(kind="knob", param=p, deck=c + 1, name=NAMES[p], cx=x, cy=y, size=face3d.KNOB, style="deck", **win))
    px, py, pw, ph = face3d.PLOT
    for i, (p, x, w) in enumerate((("Low", px, face3d.SPLIT_W), ("High", px + face3d.SPLIT_W, pw - face3d.SPLIT_W))):
        wg.append(dict(kind="curve", param=p, id=p + " curve", idx=i, x=x, y=py, w=w, h=ph, cx=x + w / 2, cy=py + ph / 2))
    return wg


def placed(ch):
    wg = skin.place(ch, page_widgets())
    for w in wg:
        if w["kind"] == "curve":
            w["box"] = [*ch.centred(w["cx"], w["cy"], w["w"], w["h"]), w["w"], w["h"]]
    # the treadle itself is the footswitch: a clear touch key over the rubber pad
    x, y, w, h = face3d.PAD
    wg.append(dict(kind="stomp", param="Engage", id="treadle", box=ch.rect(x + 6, y + 6, w - 12, h - 12)))
    return wg


def pedal_rects(face):
    return [skin.qrect([w for w in face if w.get("deck") == c + 1], col) for c, col in enumerate(DECK_COLS)]


# ------------------------------------------------------------------------------------------------------------------
# TUI
# ------------------------------------------------------------------------------------------------------------------
def build_tui(face):
    defs = list(skin.defs(face, VALUE).items())
    ch = []
    for w in face:
        remap = [("Data", H(w["param"]))]
        if w["kind"] == "curve":
            img = obj(("version", 2), ("imageType", "FilmStrip"), ("colour", "0"), ("image", "curve%d.png" % w["idx"]), ("numFrames", CURVE_N),
                      ("handleName", "Data"))
            ch.append(entry(w["id"], "Image", img, "%d %d %d %d" % tuple(w["box"]), "No", "Show", "Always", remap=remap))
        else:
            ch.append(skin.entry_for(w, H, remap))
    bgc = "ff120e0b"
    defs.append(("knob overlay", overlay_component("KnobOverlay", knob_overlay_data(False), bgc)))
    defs.append(("menu overlay", overlay_component("MenuOverlay", menu_overlay_data(), bgc)))
    tabs = [obj(("version", 1), ("tabName", "PEDAL"), ("fnKeyIndex", 0), ("fnKeySubIndex", 0),
                ("componentDefinition", component_definition([], ch, "ff120e0b", bg_image="bg_pedal.png")),
                ("qlinkBoundsData", pedal_rects(face)))]
    bdefs, bchildren, brects = bent_board.tui_page(bent_spec.SPEC, H)
    defs.extend(bdefs.items())
    tabs.append(obj(("version", 1), ("tabName", "BENT"), ("fnKeyIndex", 1), ("fnKeySubIndex", 0),
                    ("componentDefinition", component_definition([], bchildren, "ff120e0b", bg_image="bg_bent.png")),
                    ("qlinkBoundsData", brects)))
    replacements = [obj(("key", H(n)), ("value", list(c))) for n, c in CHOICES.items()]
    replacements += [obj(("key", H(n)), ("value", ["Off", "On"])) for n in BOOLS]
    page = obj(("version", 1),
               ("componentDefinitions", obj(("version", 2), ("importFiles", []),
                                            ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs]))),
               ("replacementStrings", replacements),
               ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("tabs", tabs))
    return obj(("pageData", page))


def build_qlinks():
    def qmap(groups):
        m = {}
        for c, params in enumerate(groups):
            for r, p in enumerate(params):
                m[13 + c - 4 * r] = P[p]
        return Obj(("Q-Link %d" % q, m.get(q, -1)) for q in range(1, 17))

    entries = [obj(("Tab", 1), ("SubTab", 1), ("Bank Direction", "Column"), ("Q-Links", qmap(DECK_COLS))),
               obj(("Tab", 2), ("SubTab", 1), ("Bank Direction", "Column"),
                   ("Q-Links", qmap(bent_spec.qlink_columns(bent_spec.SPEC))))]
    prog = qmap(DECK_COLS)
    return obj(("version", 4), ("info", obj(("version", 1), ("type", "CompleteDescription"))),
               ("Screen Mode Q-Links", obj(("version", 4), ("map", entries))),
               ("Program Mode Q-Links", prog))


# ------------------------------------------------------------------------------------------------------------------
# Previews
# ------------------------------------------------------------------------------------------------------------------
def render_preview(bg, face, assets, qrects=None):
    im = bg.copy()
    d = ImageDraw.Draw(im, "RGBA")
    fnt = ImageFont.truetype(SEMI, 21)
    for w in face:
        if w["kind"] == "curve":
            fr = stomp3d.frame(assets["curve%d.png" % w["idx"]], int(round(NORM[w["param"]] * (CURVE_N - 1))), CURVE_N)
            im.alpha_composite(fr, tuple(w["box"][:2]))
        else:
            skin.preview(im, w, assets, NORM.get, DEMO_TEXT.get(w["param"], ""), fnt, VALUE)
    for q in qrects or ():
        x, y, w, h = map(int, q.split())
        d.rounded_rectangle([x, y, x + w, y + h], radius=10, outline=(255, 162, 26, 255), width=3)
    return im


def check_params(params_json):
    with open(params_json, encoding="utf-8") as f:
        params = json.load(f)["params"]
    names = [p["name"] for p in params]
    if names != PARAMS:
        sys.exit("make_skin: the plugin's parameters differ from the skin's list:\n%s\n%s" % (names, PARAMS))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("params")
    ap.add_argument("out")
    ap.add_argument("--preview")
    ap.add_argument("--scene", help="only write the 3D scene for tools/stomp3d/bake.py into this folder")
    ap.add_argument("--marker-font", default="sedgwick", help="sedgwick (ships) or a path to a font for mock-ups only")
    a = ap.parse_args()
    if a.marker_font != "sedgwick":
        bent_board.set_marker_font("slopdogz", a.marker_font)
    check_params(a.params)
    if a.scene:
        face3d.build(page_widgets()).export(a.scene)
        return
    ch = stomp3d.Chassis(CHASSIS)
    face = placed(ch)
    if os.path.isdir(a.out):
        shutil.rmtree(a.out)
    os.makedirs(a.out)
    assets = {}

    def save(name, im):
        assets[name] = im
        im.save(os.path.join(a.out, name), optimize=True)

    line = dict(color=(22, 16, 12), width=4.6, edge=None, r0=.0, r1=.62)
    deck_line = dict(color=(246, 158, 76), width=3.8, edge=None, r0=.12, r1=.74)
    skin.save_parts(ch, [w for w in face if w["kind"] != "curve"], save, {"face": line, "deck": deck_line}, SEMI)
    for i in (0, 1):
        save("curve%d.png" % i, curve_strip(i))
    bg_pedal = ch.background()
    bg_pedal.convert("RGB").save(os.path.join(a.out, "bg_pedal.png"), optimize=True)
    bg_bent = bent_board.render_page(bent_spec.SPEC)
    bg_bent.save(os.path.join(a.out, "bg_bent.png"), optimize=True)
    for n, im in bent_board.make_assets(bent_spec.SPEC).items():
        save(n, im)
    with open(os.path.join(a.out, "TUI.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_tui(face)) + "\n")
    with open(os.path.join(a.out, "Q-Links.json"), "w", encoding="utf-8", newline="\n") as f:
        f.write(dump_json(build_qlinks()) + "\n")
    if a.preview:
        os.makedirs(a.preview, exist_ok=True)
        render_preview(bg_pedal, face, assets, pedal_rects(face)).convert("RGB").save(os.path.join(a.preview, "Chainsawz - PEDAL.png"))
        render_preview(bg_pedal, face, assets).convert("RGB").save(os.path.join(a.preview, "Chainsawz - PEDAL (clean).png"))
        bent_board.page_with_widgets(bg_bent, bent_spec.SPEC, assets, bent_spec.DEMO).convert("RGB").save(
            os.path.join(a.preview, "Chainsawz - BENT.png"))
    total = sum(os.path.getsize(os.path.join(a.out, n)) for n in os.listdir(a.out))
    print("make_skin: %d files, %.1f KB" % (len(os.listdir(a.out)), total / 1024))


if __name__ == "__main__":
    main()
