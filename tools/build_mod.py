"""Build all Clearer Criminal Profile variants, verified GFx binaries,
zopfli chunk-delta manifests, and visual verification sheets.

Zero game files are modified. Reads stock GFX slices read-only from:
  C:\\Grand Theft Auto VI\\game\\data.rpf
and writes self-contained variant packages into:
  D:\\GTA6\\GTA6_mods\\ClearerCriminalProfile\\variants\\
and preview images into:
  D:\\GTA6\\GTA6_mods\\ClearerCriminalProfile\\previews\\
"""

from __future__ import annotations

import base64
import copy
import hashlib
import json
import math
import pathlib
import struct
import sys
import zlib
from typing import Any

import numpy as np
from PIL import Image, ImageDraw, ImageFont
import zopfli.zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import swf_codec as sc

DEFAULT_GAME_DATA_RPF = pathlib.Path(r"C:\Grand Theft Auto VI\game\data.rpf")

# Verified offsets inside GTA VI 1.0.2.1 data.rpf (nested scaleform_platform_xbsx.rpf)
GFX_ENTRIES = [
    {"name": "generic_movie.gfx",      "rpf_off": 0x1176F000, "dlen": 314641, "prof_sym": "BlipTemperament05_VIEW", "hard_sym": "BlipTemperament04_VIEW"},
    {"name": "hud.gfx",                "rpf_off": 0x11786000, "dlen": 824949, "prof_sym": None, "hard_sym": None},
    {"name": "map_scripted_movie.gfx", "rpf_off": 0x117DA000, "dlen": 777092, "prof_sym": "BlipTemperament05_VIEW", "hard_sym": "BlipTemperament04_VIEW"},
]

# Color palettes (exact RGB replacements for unshared Temperament shapes only!)
# Vanilla Professional colors:
#   #FFDE98 (255,222,152) primary face fill
#   #FFF9CB (255,249,203) brightest highlight & VeryPositive
#   #FFE7B3 (255,231,179) mid highlight
#   #FEA85F (254,168, 95) horns / accent
#   #D4B87E (212,184,126) shadow rim
# Vanilla Hardened colors:
#   #FFC289 (255,194,137) primary face fill
#   #FFCB9B (255,203,155) brightest highlight
#   #E3883B (227,136, 59) horns / accent
#   #D9A575 (217,165,117) shadow rim

PROF_ICE_BLUE = {
    (255, 222, 152): (56, 189, 248),   # #38BDF8 Crisp Cyan / Ice Blue
    (255, 249, 203): (186, 230, 253),  # #BAE6FD Frost Highlight
    (255, 231, 179): (125, 211, 252),  # #7DD3FC Mid Highlight
    (254, 168, 95):  (2, 132, 199),    # #0284C7 Deep Sky Horns
    (212, 184, 126): (3, 105, 161),    # #0369A1 Slate Cyan Rim
}

PROF_OKABE_SKY = {
    (255, 222, 152): (86, 180, 233),   # #56B4E9 Okabe-Ito Sky Blue
    (255, 249, 203): (194, 231, 251),  # #C2E7FB Highlight
    (255, 231, 179): (135, 204, 243),  # #87CCF3 Mid Highlight
    (254, 168, 95):  (0, 114, 178),    # #0072B2 Okabe-Ito Deep Blue Horns
    (212, 184, 126): (0, 82, 130),     # #005282 Deep Blue Rim
}

HARD_OKABE_VERMILION = {
    (255, 194, 137): (232, 122, 43),   # #E87A2B Vivid Vermilion Face
    (255, 203, 155): (245, 166, 108),  # #F5A66C Warm Highlight
    (227, 136, 59):  (213, 94, 0),     # #D55E00 Okabe-Ito Vermilion Horns
    (217, 165, 117): (155, 65, 0),     # #9B4100 Deep Vermilion Rim
}

PROF_EMERALD = {
    (255, 222, 152): (52, 211, 153),   # #34D399 Emerald Green
    (255, 249, 203): (167, 243, 208),  # #A7F3D0 Mint Highlight
    (255, 231, 179): (110, 231, 183),  # #6EE7B7 Mid Highlight
    (254, 168, 95):  (5, 150, 105),    # #059669 Deep Emerald Horns
    (212, 184, 126): (4, 120, 87),     # #047857 Forest Rim
}

VARIANTS = [
    {
        "id": "01_ColorOnly_IceBlue",
        "title": "Color-Only (Purist)",
        "subtitle": "Ice Blue #38BDF8 | Vanilla silhouette & animation",
        "prof_map": PROF_ICE_BLUE,
        "hard_map": None,
        "add_pip": False,
        "stroke_rgba": None,
        "stroke_px": 0.0,
        "hard_stroke_px": 0.0,
        "crest_rgba": None,
        "badge_bg": (11, 18, 32, 255),
        "badge_rim": (56, 189, 248, 255),
        "badge_fg": (240, 249, 255, 255),
        "zopfli_iters": 15,
    },
    {
        "id": "02_ColorPlusPip_IceBlue_Recommended",
        "title": "Color + Micro-Pip (Recommended)",
        "subtitle": "Ice Blue #38BDF8 + Checkmark Diamond Pip + Crisp Border",
        "prof_map": PROF_ICE_BLUE,
        "hard_map": None,
        "add_pip": True,
        "stroke_rgba": (11, 18, 32, 248),
        "stroke_px": 2.8,
        "hard_stroke_px": 0.0,
        "crest_rgba": (224, 242, 254, 200),
        "badge_bg": (11, 18, 32, 255),
        "badge_rim": (56, 189, 248, 255),
        "badge_fg": (240, 249, 255, 255),
        "zopfli_iters": 15,
    },
    {
        "id": "03_Colorblind_OkabeIto",
        "title": "Colorblind High-Contrast",
        "subtitle": "Okabe-Ito Sky Blue #56B4E9 vs Vermilion #D55E00 + Thick Border",
        "prof_map": PROF_OKABE_SKY,
        "hard_map": HARD_OKABE_VERMILION,
        "add_pip": True,
        "stroke_rgba": (9, 13, 22, 255),
        "stroke_px": 4.2,
        "hard_stroke_px": 4.2,
        "crest_rgba": (224, 244, 255, 215),
        "badge_bg": (9, 13, 22, 255),
        "badge_rim": (135, 204, 243, 255),
        "badge_fg": (255, 255, 255, 255),
        "zopfli_iters": 15,
    },
    {
        "id": "04_Emerald_Green_Bonus",
        "title": "Emerald Green + Micro-Pip",
        "subtitle": "Alternative Emerald #34D399 palette + Checkmark Diamond Pip",
        "prof_map": PROF_EMERALD,
        "hard_map": None,
        "add_pip": True,
        "stroke_rgba": (6, 32, 25, 248),
        "stroke_px": 2.8,
        "hard_stroke_px": 0.0,
        "crest_rgba": (209, 250, 229, 200),
        "badge_bg": (6, 32, 25, 255),
        "badge_rim": (52, 211, 153, 255),
        "badge_fg": (236, 253, 245, 255),
        "zopfli_iters": 15,
    },
]


# ---------------------------------------------------------------------------
# Extract chunks from stock data.rpf (read-only!)
# ---------------------------------------------------------------------------

def extract_gfx_chunks(rpf_bytes: bytes, start_off: int, declared_len: int) -> tuple[bytes, list[dict[str, Any]]]:
    total = bytearray()
    cur = start_off
    chunks: list[dict[str, Any]] = []
    idx = 0
    while len(total) < declared_len:
        if rpf_bytes[cur] != 0x78:
            cur = (cur + 15) & ~15
        d = zlib.decompressobj()
        pos = cur
        dec = bytearray()
        while not d.eof and pos < len(rpf_bytes):
            end = min(len(rpf_bytes), pos + 65536)
            dec.extend(d.decompress(rpf_bytes[pos:end]))
            pos = end
        orig_clen = (pos - len(d.unused_data)) - cur
        slot16 = (orig_clen + 15) & ~15
        dec_bytes = bytes(dec)
        chunks.append({
            "index": idx,
            "rpf_off": cur,
            "dec_start": len(total),
            "dec_len": len(dec_bytes),
            "orig_comp_len": orig_clen,
            "slot16_len": slot16,
            "orig_sha256": hashlib.sha256(dec_bytes).hexdigest(),
        })
        total.extend(dec_bytes)
        cur += orig_clen
        if len(total) < declared_len:
            cur = (cur + 15) & ~15
        idx += 1
    assert len(total) == declared_len, f"Expected {declared_len}, got {len(total)}"
    return bytes(total), chunks


# ---------------------------------------------------------------------------
# SWF vector surgery helpers
# ---------------------------------------------------------------------------

def make_diamond_layer(cx_px: float, cy_px: float, r_px: float, fill_rgba, stroke_rgba, stroke_px: float, ver: int) -> dict[str, Any]:
    cx, cy, r = round(cx_px * 20), round(cy_px * 20), round(r_px * 20)
    lines = []
    ls = None
    if stroke_px > 0 and stroke_rgba is not None:
        if ver == 4:
            lines.append({"w": round(stroke_px * 20), "f1": 0, "f2": 0, "miter": None, "rgba": stroke_rgba})
        else:
            lines.append({"w": round(stroke_px * 20), "rgba": stroke_rgba})
        ls = 1
    recs = [
        {"t": "S", "move": (cx, cy - r), "f0": 1, "f1": None, "ls": ls},
        {"t": "L", "dx": r, "dy": r},
        {"t": "L", "dx": -r, "dy": r},
        {"t": "L", "dx": -r, "dy": -r},
        {"t": "L", "dx": r, "dy": -r},
    ]
    return {"fills": [{"kind": "solid", "rgba": fill_rgba}], "lines": lines, "recs": recs}


def make_check_layer(cx_px: float, cy_px: float, s_px: float, color_rgba, width_px: float, ver: int) -> dict[str, Any]:
    x0, y0 = round((cx_px - s_px * 0.50) * 20), round((cy_px + s_px * 0.02) * 20)
    dx1, dy1 = round((s_px * 0.34) * 20), round((s_px * 0.38) * 20)
    dx2, dy2 = round((s_px * 0.72) * 20), round((-s_px * 0.80) * 20)
    if ver == 4:
        ln = {"w": round(width_px * 20), "f1": 0, "f2": 0, "miter": None, "rgba": color_rgba}
    else:
        ln = {"w": round(width_px * 20), "rgba": color_rgba}
    recs = [
        {"t": "S", "move": (x0, y0), "f0": 0, "f1": 0, "ls": 1},
        {"t": "L", "dx": dx1, "dy": dy1},
        {"t": "L", "dx": dx2, "dy": dy2},
    ]
    return {"fills": [], "lines": [ln], "recs": recs}


def recolor_rgba(rgba: tuple[int, int, int, int], cmap: dict[tuple[int, int, int], tuple[int, int, int]]) -> tuple[int, int, int, int]:
    rgb = rgba[:3]
    if rgb in cmap:
        nr, ng, nb = cmap[rgb]
        return (nr, ng, nb, rgba[3])
    return rgba


def recolor_shape_inplace(buf: bytearray, defs: dict, cids: set[int], cmap: dict[tuple[int, int, int], tuple[int, int, int]]) -> int:
    changed = 0
    for c in sorted(cids):
        if c not in defs:
            continue
        tid, _hpos, pos, tl = defs[c]
        if tid == 39:
            continue
        for off, col, ha, _kind in sc.collect_color_offsets(buf, tid, pos, tl):
            rgb = col[:3]
            if rgb in cmap:
                nr, ng, nb = cmap[rgb]
                buf[off] = nr
                buf[off + 1] = ng
                buf[off + 2] = nb
                changed += 1
    return changed


def expand_bounds(bounds: tuple[int, int, int, int], x0_px: float, x1_px: float, y0_px: float, y1_px: float) -> tuple[int, int, int, int]:
    return (
        min(bounds[0], round(x0_px * 20)),
        max(bounds[1], round(x1_px * 20)),
        min(bounds[2], round(y0_px * 20)),
        max(bounds[3], round(y1_px * 20)),
    )


def patch_face_circle_tag(buf: bytearray, defs: dict, cid: int, variant: dict[str, Any], is_hard: bool = False) -> None:
    """Patch a 166/167-byte DefineShape3 face circle (hud c1750, gen c215, map c644, or Hardened c1723/c1284/c626)."""
    tid, _hpos, pos, tl = defs[cid]
    sh = sc.parse_shape_layers(buf, tid, pos, tl)
    cmap = variant["hard_map"] if is_hard else variant["prof_map"]
    if cmap:
        for ly in sh["layers"]:
            for f in ly["fills"]:
                if f["kind"] == "solid":
                    f["rgba"] = recolor_rgba(f["rgba"], cmap)
    stroke_px = variant["hard_stroke_px"] if is_hard else variant["stroke_px"]
    stroke_rgba = variant["stroke_rgba"]
    if stroke_px > 0 and stroke_rgba is not None:
        sh["layers"][0]["lines"] = [{"w": round(stroke_px * 20), "rgba": stroke_rgba}]
        sh["layers"][0]["recs"][0]["ls"] = 1
        pad = stroke_px * 0.6
        sh["bounds"] = expand_bounds(sh["bounds"], -25.1 - pad, 25.1 + pad, -25.1 - pad, 25.1 + pad)

    if not is_hard and variant["add_pip"]:
        # Replace L1 (subtle alpha=43 shadow arc) with crisp dark diamond badge + cyan/sky rim,
        # upgrade L2 specular crest highlight to crisp ice/mint glow,
        # append L3 crisp bright checkmark glyph!
        sh["layers"][1] = make_diamond_layer(18.5, 18.5, 8.6, variant["badge_bg"], variant["badge_rim"], 1.8, sh["ver"])
        if variant["crest_rgba"] is not None:
            sh["layers"][2]["fills"][0]["rgba"] = variant["crest_rgba"]
        sh["layers"].append(make_check_layer(18.5, 18.8, 6.2, variant["badge_fg"], 2.5, sh["ver"]))
        sh["bounds"] = expand_bounds(sh["bounds"], -25.0, 29.0, -25.0, 29.0)

    if is_hard and len(sh["layers"]) > 1 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_outer_ring_half_arcs(sh["layers"][1], 380.0, 120.0)
    if is_hard and len(sh["layers"]) > 2 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_tiny_edges(sh["layers"][2], max_twips=40)

    enc = sc.encode_shape_layers(sh, target_len=tl)
    assert len(enc) == tl, f"cid={cid} len mismatch {len(enc)} != {tl}"
    buf[pos:pos + tl] = enc


def _split_subpaths(layer: dict[str, Any]) -> list[list[dict[str, Any]]]:
    """Split a layer's records into individual subpaths starting at each MoveTo style record."""
    groups: list[list[dict[str, Any]]] = []
    cur: list[dict[str, Any]] = []
    for r in layer["recs"]:
        if r["t"] == "S" and r["move"] is not None:
            if cur:
                groups.append(cur)
            cur = [r]
        else:
            cur.append(r)
    if cur:
        groups.append(cur)
    return groups


def _subpath_bbox(sub: list[dict[str, Any]]) -> tuple[float, float, float, float]:
    xs, ys = [], []
    x = y = 0.0
    for r in sub:
        if r["t"] == "S" and r["move"] is not None:
            x, y = r["move"][0] / 20.0, r["move"][1] / 20.0
            xs.append(x); ys.append(y)
        elif r["t"] == "L":
            x += r["dx"] / 20.0; y += r["dy"] / 20.0
            xs.append(x); ys.append(y)
        elif r["t"] == "Q":
            cx, cy = x + r["cdx"] / 20.0, y + r["cdy"] / 20.0
            x, y = cx + r["adx"] / 20.0, cy + r["ady"] / 20.0
            xs.extend([cx, x]); ys.extend([cy, y])
    return (min(xs), max(xs), min(ys), max(ys)) if xs else (0, 0, 0, 0)


def patch_static_composed_tag(buf: bytearray, defs: dict, cid: int, variant: dict[str, Any], is_hard: bool = False) -> None:
    """Patch full static composed DefineShape2 (hud c1813, gen c212, map c642, or Hardened c1282/c623).

    Removes ONLY the invisible inner-hole subpath inside L0 (which is 100% occluded by L1's opaque face!)
    to free ~100 bytes for the crisp outer stroke (via solid dark L0 stroke) + bottom-right diamond badge + checkmark!
    """
    tid, _hpos, pos, tl = defs[cid]
    sh = sc.parse_shape_layers(buf, tid, pos, tl)
    assert sh["ver"] == 2, f"Expected DefineShape2 for cid={cid}, got ver={sh['ver']}"
    cmap = variant["hard_map"] if is_hard else variant["prof_map"]

    # Recolor all solid fills in L1
    for ly in sh["layers"]:
        for f in ly["fills"]:
            if f["kind"] == "solid":
                if cmap:
                    f["rgba"] = recolor_rgba(f["rgba"], cmap)
                if not is_hard and variant["add_pip"] and variant["crest_rgba"] is not None:
                    # Upgrade pure highlight crescent if white-ish? Keep original white alpha untouched in ver=2 (no alpha!)
                    pass

    # Upgrade L0 dark ring color & drop occluded inner hole contour so we have ~100 B of clean room!
    stroke_px = variant["hard_stroke_px"] if is_hard else variant["stroke_px"]
    stroke_rgba = variant["stroke_rgba"]
    if (not is_hard and variant["add_pip"]) or (stroke_px > 0):
        subs = _split_subpaths(sh["layers"][0])
        # Keep the LARGEST subpath (the exact outer silhouette ring!)
        if len(subs) > 1:
            outer = max(subs, key=lambda s: (_subpath_bbox(s)[1] - _subpath_bbox(s)[0]) * (_subpath_bbox(s)[3] - _subpath_bbox(s)[2]))
            # Ensure fill style f1=1 or f0=1 is preserved!
            orig_f0 = next((r["f0"] for r in subs[0] if r["t"] == "S" and r["f0"] is not None), None)
            orig_f1 = next((r["f1"] for r in subs[0] if r["t"] == "S" and r["f1"] is not None), None)
            if outer[0]["f0"] is None and orig_f0 is not None:
                outer[0]["f0"] = orig_f0
            if outer[0]["f1"] is None and orig_f1 is not None:
                outer[0]["f1"] = orig_f1
            sh["layers"][0]["recs"] = outer
        if stroke_px > 0 and stroke_rgba is not None:
            # Make L0's dark backing sharper & add outer border stroke (DefineShape2 has RGB no alpha)
            sh["layers"][0]["fills"][0]["rgba"] = stroke_rgba[:3] + (255,)
            # Add outer contour stroke right on L0!
            add_w = 1.6 if stroke_px < 3.5 else 3.2
            sh["layers"][0]["lines"] = [{"w": round(add_w * 20), "rgba": stroke_rgba[:3] + (255,)}]
            sh["layers"][0]["recs"][0]["ls"] = 1
            pad = add_w * 0.6
            sh["bounds"] = expand_bounds(sh["bounds"], sh["bounds"][0] / 20.0 - pad, sh["bounds"][1] / 20.0 + pad,
                                         sh["bounds"][2] / 20.0 - pad, sh["bounds"][3] / 20.0 + pad)

    if not is_hard and variant["add_pip"]:
        # Append bottom-right diamond badge + bright checkmark (DefineShape2 uses RGB)
        sh["layers"].append(make_diamond_layer(18.5, 18.5, 8.6, variant["badge_bg"][:3] + (255,), variant["badge_rim"][:3] + (255,), 1.8, 2))
        sh["layers"].append(make_check_layer(18.5, 18.8, 6.2, variant["badge_fg"][:3] + (255,), 2.5, 2))

    if is_hard and len(sh["layers"]) > 1 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_outer_ring_half_arcs(sh["layers"][1], 380.0, 120.0)
    if is_hard and len(sh["layers"]) > 2 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_tiny_edges(sh["layers"][2], max_twips=40)

    enc = sc.encode_shape_layers(sh, target_len=tl)
    assert len(enc) == tl, f"cid={cid} len mismatch {len(enc)} != {tl}"
    buf[pos:pos + tl] = enc


def make_badge_with_check_layer(
    cx_px: float, cy_px: float, r_px: float, s_px: float,
    fill_rgba, rim_rgba, rim_px: float, fg_rgba, fg_px: float, ver: int
) -> dict[str, Any]:
    """Single NewStyles layer: dark diamond fill + rim stroke + bright checkmark stroke (saves 1 layer header!)."""
    cx, cy, r = round(cx_px * 20), round(cy_px * 20), round(r_px * 20)
    def mk_ln(w_px, rgba):
        if ver == 4:
            return {"w": round(w_px * 20), "f1": 0, "f2": 0, "miter": None, "rgba": rgba}
        return {"w": round(w_px * 20), "rgba": rgba}
    x0, y0 = round((cx_px - s_px * 0.50) * 20), round((cy_px + s_px * 0.02) * 20)
    dx1, dy1 = round((s_px * 0.34) * 20), round((s_px * 0.38) * 20)
    dx2, dy2 = round((s_px * 0.72) * 20), round((-s_px * 0.80) * 20)
    recs = [
        {"t": "S", "move": (cx, cy - r), "f0": 1, "f1": None, "ls": 1},
        {"t": "L", "dx": r, "dy": r},
        {"t": "L", "dx": -r, "dy": r},
        {"t": "L", "dx": -r, "dy": -r},
        {"t": "L", "dx": r, "dy": -r},
        {"t": "S", "move": (x0, y0), "f0": 0, "f1": 0, "ls": 2},
        {"t": "L", "dx": dx1, "dy": dy1},
        {"t": "L", "dx": dx2, "dy": dy2},
    ]
    return {
        "fills": [{"kind": "solid", "rgba": fill_rgba}],
        "lines": [mk_ln(rim_px, rim_rgba), mk_ln(fg_px, fg_rgba)],
        "recs": recs,
    }


def _simplify_tiny_edges(layer: dict[str, Any], max_twips: int = 24) -> None:
    """Fold sub-pixel straight stub edges (<= ~1.2 px) cleanly into the preceding/following edge
    to preserve exact visual silhouette while freeing a few bytes."""
    recs = layer["recs"]
    out: list[dict[str, Any]] = []
    i = 0
    while i < len(recs):
        r = recs[i]
        if r["t"] == "L" and abs(r["dx"]) <= max_twips and abs(r["dy"]) <= max_twips and out and out[-1]["t"] in ("L", "Q"):
            prev = out[-1]
            if prev["t"] == "L":
                prev["dx"] += r["dx"]
                prev["dy"] += r["dy"]
            else:
                prev["adx"] += r["dx"]
                prev["ady"] += r["dy"]
            i += 1
            continue
        out.append(r)
        i += 1
    layer["recs"] = out


def _simplify_outer_ring_half_arcs(layer: dict[str, Any], max_len: float = 380.0, max_dist: float = 120.0) -> None:
    """Merge pairs of consecutive quadratic arcs along smooth circular segments."""
    recs = layer["recs"]
    out: list[dict[str, Any]] = []
    i = 0
    while i < len(recs):
        r = recs[i]
        if i + 1 < len(recs) and r["t"] == "Q" and recs[i + 1]["t"] == "Q":
            r2 = recs[i + 1]
            tot_dx = r["cdx"] + r["adx"] + r2["cdx"] + r2["adx"]
            tot_dy = r["cdy"] + r["ady"] + r2["cdy"] + r2["ady"]
            mx = r["cdx"] + r["adx"]
            my = r["cdy"] + r["ady"]
            cx = round(2 * mx - 0.5 * tot_dx)
            cy = round(2 * my - 0.5 * tot_dy)
            if math.hypot(tot_dx, tot_dy) <= max_len and math.hypot(cx - 0.5 * tot_dx, cy - 0.5 * tot_dy) <= max_dist:
                out.append({"t": "Q", "cdx": cx, "cdy": cy, "adx": tot_dx - cx, "ady": tot_dy - cy})
                i += 2
                continue
        out.append(r)
        i += 1
    layer["recs"] = out


def patch_emoji_ring_tag(buf: bytearray, defs: dict, cid: int, variant: dict[str, Any], is_hard: bool = False) -> None:
    """Patch BlipEmojiTemperamentPositive c742 (325 B) or SmallNegative c1 (331 B)."""
    tid, _hpos, pos, tl = defs[cid]
    sh = sc.parse_shape_layers(buf, tid, pos, tl)
    assert sh["ver"] == 2
    cmap = variant["hard_map"] if is_hard else variant["prof_map"]
    for ly in sh["layers"]:
        for f in ly["fills"]:
            if f["kind"] == "solid" and cmap:
                f["rgba"] = recolor_rgba(f["rgba"], cmap)
    stroke_px = variant["hard_stroke_px"] if is_hard else variant["stroke_px"]
    stroke_rgba = variant["stroke_rgba"]
    if stroke_px > 0 and stroke_rgba is not None:
        sh["layers"][0]["fills"][0]["rgba"] = stroke_rgba[:3] + (255,)
        add_w = 1.6 if stroke_px < 3.5 else 3.2
        sh["layers"][0]["lines"] = [{"w": round(add_w * 20), "rgba": stroke_rgba[:3] + (255,)}]
        sh["layers"][0]["recs"][0]["ls"] = 1
        pad = add_w * 0.6
        sh["bounds"] = expand_bounds(sh["bounds"], sh["bounds"][0] / 20.0 - pad, sh["bounds"][1] / 20.0 + pad,
                                     sh["bounds"][2] / 20.0 - pad, sh["bounds"][3] / 20.0 + pad)
    if not is_hard and variant["add_pip"]:
        # c742 center is (27.1, 20.8) with radius ~26 -> bottom-right outer ring is (44.5, 38.0)!
        # Fold diamond badge + rim + checkmark into ONE single NewStyles layer to stay compact!
        sh["layers"].append(make_badge_with_check_layer(
            44.5, 38.0, 8.2, 5.9,
            variant["badge_bg"][:3] + (255,),
            variant["badge_rim"][:3] + (255,), 1.7,
            variant["badge_fg"][:3] + (255,), 2.4, 2
        ))
    if len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_tiny_edges(sh["layers"][0], max_twips=50)
        _simplify_tiny_edges(sh["layers"][1], max_twips=30)
    if len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_outer_ring_half_arcs(sh["layers"][0], 380.0, 120.0)
        _simplify_outer_ring_half_arcs(sh["layers"][1], 320.0, 100.0)
    if len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_outer_ring_half_arcs(sh["layers"][0], 500.0, 180.0)
        _simplify_outer_ring_half_arcs(sh["layers"][1], 500.0, 160.0)
    if is_hard and len(sh["layers"]) > 1 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_outer_ring_half_arcs(sh["layers"][1], 380.0, 120.0)
    if is_hard and len(sh["layers"]) > 2 and len(sc.encode_shape_layers(sh, None)) > tl:
        _simplify_tiny_edges(sh["layers"][2], max_twips=40)

    enc = sc.encode_shape_layers(sh, target_len=tl)
    assert len(enc) == tl, f"cid={cid} len mismatch {len(enc)} != {tl}"
    buf[pos:pos + tl] = enc


def patch_gfx(gfx_name: str, stock_bytes: bytes, variant: dict[str, Any]) -> tuple[bytes, dict[str, Any]]:
    buf = bytearray(stock_bytes)
    defs, syms = sc.build_index(buf)
    stats: dict[str, Any] = {"recolored_slots": 0, "edited_shapes": []}

    if gfx_name == "generic_movie.gfx":
        prof_cid = [c for c, n in syms.items() if "BlipTemperament05_VIEW" in n][0]
        hard_cid = [c for c, n in syms.items() if "BlipTemperament04_VIEW" in n][0]
        prof_sh = sc.transitive_shapes(buf, defs, prof_cid)
        hard_sh = sc.transitive_shapes(buf, defs, hard_cid)
        shared = prof_sh & hard_sh
        stats["recolored_slots"] += recolor_shape_inplace(buf, defs, prof_sh - shared, variant["prof_map"])
        if variant["hard_map"]:
            stats["recolored_slots"] += recolor_shape_inplace(buf, defs, hard_sh - shared, variant["hard_map"])
        if variant["add_pip"] or variant["stroke_px"] > 0:
            patch_static_composed_tag(buf, defs, 212, variant, is_hard=False)
            patch_face_circle_tag(buf, defs, 215, variant, is_hard=False)
            stats["edited_shapes"].extend([212, 215])
        if variant["hard_stroke_px"] > 0:
            patch_static_composed_tag(buf, defs, 1282, variant, is_hard=True)
            patch_face_circle_tag(buf, defs, 1284, variant, is_hard=True)
            stats["edited_shapes"].extend([1282, 1284])

    elif gfx_name == "map_scripted_movie.gfx":
        prof_cid = [c for c, n in syms.items() if "BlipTemperament05_VIEW" in n][0]
        hard_cid = [c for c, n in syms.items() if "BlipTemperament04_VIEW" in n][0]
        prof_sh = sc.transitive_shapes(buf, defs, prof_cid)
        hard_sh = sc.transitive_shapes(buf, defs, hard_cid)
        shared = prof_sh & hard_sh
        stats["recolored_slots"] += recolor_shape_inplace(buf, defs, prof_sh - shared, variant["prof_map"])
        if variant["hard_map"]:
            stats["recolored_slots"] += recolor_shape_inplace(buf, defs, hard_sh - shared, variant["hard_map"])
        if variant["add_pip"] or variant["stroke_px"] > 0:
            patch_static_composed_tag(buf, defs, 642, variant, is_hard=False)
            patch_face_circle_tag(buf, defs, 644, variant, is_hard=False)
            stats["edited_shapes"].extend([642, 644])
        if variant["hard_stroke_px"] > 0:
            patch_static_composed_tag(buf, defs, 623, variant, is_hard=True)
            patch_face_circle_tag(buf, defs, 626, variant, is_hard=True)
            stats["edited_shapes"].extend([623, 626])

    elif gfx_name == "hud.gfx":
        tc = [c for c, n in syms.items() if n.endswith("TemperamentComp_VIEW")][0]
        prof_tc = sc.transitive_shapes(buf, defs, tc, 8) | sc.transitive_shapes(buf, defs, tc, 12)
        other_tc = set()
        for fr in range(23):
            if fr not in (8, 12):
                other_tc |= sc.transitive_shapes(buf, defs, tc, fr)
        hard_tc = set()
        for fr in (4, 7, 11, 16):
            hard_tc |= sc.transitive_shapes(buf, defs, tc, fr)
        other_no_h = set()
        for fr in range(23):
            if fr not in (4, 7, 11, 16):
                other_no_h |= sc.transitive_shapes(buf, defs, tc, fr)
        pos_cid = [c for c, n in syms.items() if n.endswith(".BlipEmojiTemperamentPositive")][0]
        vpos_cid = [c for c, n in syms.items() if n.endswith(".BlipEmojiTemperamentVeryPositive")][0]
        sneg_cid = [c for c, n in syms.items() if n.endswith(".BlipEmojiTemperamentSmallNegative")][0]

        pos_sh = sc.transitive_shapes(buf, defs, pos_cid)
        vpos_sh = sc.transitive_shapes(buf, defs, vpos_cid)
        sneg_sh = sc.transitive_shapes(buf, defs, sneg_cid)
        # Never touch shared dark ring c2
        shared_emoji = (pos_sh & sneg_sh) | (vpos_sh & sneg_sh)

        prof_all = (prof_tc - other_tc) | ((pos_sh | vpos_sh) - shared_emoji)
        hard_all = (hard_tc - other_no_h) | (sneg_sh - shared_emoji)

        stats["recolored_slots"] += recolor_shape_inplace(buf, defs, prof_all, variant["prof_map"])
        if variant["hard_map"]:
            stats["recolored_slots"] += recolor_shape_inplace(buf, defs, hard_all, variant["hard_map"])
        if variant["add_pip"] or variant["stroke_px"] > 0:
            patch_face_circle_tag(buf, defs, 1750, variant, is_hard=False)
            patch_static_composed_tag(buf, defs, 1813, variant, is_hard=False)
            patch_emoji_ring_tag(buf, defs, 742, variant, is_hard=False)
            stats["edited_shapes"].extend([1750, 1813, 742])
        if variant["hard_stroke_px"] > 0:
            patch_face_circle_tag(buf, defs, 1723, variant, is_hard=True)
            patch_emoji_ring_tag(buf, defs, 1, variant, is_hard=True)
            stats["edited_shapes"].extend([1723, 1])

    assert len(buf) == len(stock_bytes)
    return bytes(buf), stats


# ---------------------------------------------------------------------------
# Colorblind simulation matrices (Machado et al. 2009, severity 1.0)
# ---------------------------------------------------------------------------

CB_MATRICES = {
    "Normal": np.eye(3, dtype=np.float32),
    "Protanopia": np.array([[0.152286, 1.052583, -0.204868],
                            [0.114503, 0.786281,  0.099216],
                            [-0.003882, -0.048116, 1.051998]], dtype=np.float32),
    "Deuteranopia": np.array([[0.367322, 0.860646, -0.227968],
                              [0.280085, 0.672501,  0.047413],
                              [-0.011820, 0.042940,  0.968881]], dtype=np.float32),
    "Tritanopia": np.array([[1.255528, -0.076749, -0.178779],
                            [-0.078411, 0.930809,  0.147602],
                            [0.004733,  0.691367,  0.303900]], dtype=np.float32),
    "Grayscale": np.array([[0.2126, 0.7152, 0.0722],
                           [0.2126, 0.7152, 0.0722],
                           [0.2126, 0.7152, 0.0722]], dtype=np.float32),
}


def sim_cb(img: Image.Image, mode: str) -> Image.Image:
    mat = CB_MATRICES[mode]
    a = np.asarray(img.convert("RGB"), dtype=np.float32) / 255.0
    # sRGB -> linear
    lin = np.where(a <= 0.04045, a / 12.92, ((a + 0.055) / 1.055) ** 2.4)
    out_lin = np.clip(lin @ mat.T, 0.0, 1.0)
    # linear -> sRGB
    out = np.where(out_lin <= 0.0031308, out_lin * 12.92, 1.055 * (out_lin ** (1.0 / 2.4)) - 0.055)
    return Image.fromarray(np.round(out * 255.0).clip(0, 255).astype(np.uint8), "RGB")


def make_bg(kind: str, w: int, h: int) -> Image.Image:
    y = np.linspace(0, 1, h, dtype=np.float32)[:, None]
    x = np.linspace(0, 1, w, dtype=np.float32)[None, :]
    z = np.zeros((h, w), dtype=np.float32)
    if kind == "Vice City Sky":
        r = 120 + 130 * y + z
        g = 195 + 48 * y + z
        b = 248 - 10 * y + z
    elif kind == "Sunny Beach":
        r = np.where(y < 0.65, 250 - 30 * y, 240 - 20 * (y - 0.65)) + z
        g = np.where(y < 0.65, 195 - 50 * y, 215 - 30 * (y - 0.65)) + z
        b = np.where(y < 0.65, 130 + 60 * (1 - y), 145 - 40 * (y - 0.65)) + z
    elif kind == "Neon Night":
        r = 28 + 180 * np.exp(-((x - 0.25) ** 2 + (y - 0.4) ** 2) * 14) + 55 * y
        g = 16 + 40 * np.exp(-((x - 0.78) ** 2 + (y - 0.55) ** 2) * 14) + 18 * x
        b = 58 + 170 * np.exp(-((x - 0.72) ** 2 + (y - 0.45) ** 2) * 11) + 45 * (1 - y)
    else:
        r = np.full((h, w), 28.0)
        g = np.full((h, w), 31.0)
        b = np.full((h, w), 38.0)
    rgb = np.stack([np.clip(r, 0, 255), np.clip(g, 0, 255), np.clip(b, 0, 255)], axis=-1).astype(np.uint8)
    return Image.fromarray(rgb, "RGB").convert("RGBA")


def _mk_empty_deflate_pad(m_fixed: int) -> bytes:
    """Byte-aligned RFC 1951 zero-output non-final blocks (m fixed-Huffman empty blocks + 1 stored empty block)."""
    bits = 0
    nbits = 0
    for _ in range(m_fixed):
        bits |= (0 << nbits); nbits += 1  # BFINAL=0
        bits |= (1 << nbits); nbits += 2  # BTYPE=01 (fixed Huffman)
        bits |= (0 << nbits); nbits += 7  # symbol 256 (EOB)
    bits |= (0 << nbits); nbits += 1      # BFINAL=0
    bits |= (0 << nbits); nbits += 2      # BTYPE=00 (stored)
    while nbits % 8:
        nbits += 1
    return bits.to_bytes(nbits // 8, "little") + b"\x00\x00\xff\xff"


_PAD5 = _mk_empty_deflate_pad(0)
_PAD6 = _mk_empty_deflate_pad(1)
_PAD7 = _mk_empty_deflate_pad(2)
_PAD9 = _mk_empty_deflate_pad(3)


def pad_zlib_to_exact_length(zbytes: bytes, target_len: int) -> bytes:
    """Pad a valid zlib stream with RFC 1951 zero-output non-final blocks so its
    compressed length equals target_len EXACTLY, with Z_STREAM_END at the final byte
    and ZERO trailing bytes after the Adler-32 trailer.
    """
    spare = target_len - len(zbytes)
    if spare == 0:
        return zbytes
    if spare < 0:
        raise ValueError(f"Cannot shrink zlib stream by {-spare} bytes")
    if spare == 5:
        prefix = _PAD5
    elif spare == 6:
        prefix = _PAD6
    elif spare == 7:
        prefix = _PAD7
    elif spare == 9:
        prefix = _PAD9
    elif spare >= 10:
        rem = spare % 5
        b, c = {0: (0, 0), 1: (1, 0), 2: (0, 1), 3: (1, 1), 4: (0, 2)}[rem]
        a = (spare - (6 * b + 7 * c)) // 5
        if a < 0:
            raise ValueError(f"Impossible spare={spare}")
        prefix = _PAD5 * a + _PAD6 * b + _PAD7 * c
    else:
        raise ValueError(f"Cannot RFC-1951 pad spare={spare} bytes (need 0, 5..7, 9, or >=10)")
    assert len(prefix) == spare
    out = zbytes[:2] + prefix + zbytes[2:]
    assert len(out) == target_len
    return out


# ---------------------------------------------------------------------------
# Main build pipeline
# ---------------------------------------------------------------------------

def main() -> int:
    print(f"Reading stock {DEFAULT_GAME_DATA_RPF} ...")
    rpf_bytes = DEFAULT_GAME_DATA_RPF.read_bytes()
    rpf_sha256 = hashlib.sha256(rpf_bytes).hexdigest()
    print(f"  data.rpf size={len(rpf_bytes)} sha256={rpf_sha256[:16]}...")

    stock_gfxs: dict[str, bytes] = {}
    stock_chunks: dict[str, list[dict[str, Any]]] = {}
    for entry in GFX_ENTRIES:
        raw, chs = extract_gfx_chunks(rpf_bytes, entry["rpf_off"], entry["dlen"])
        assert raw[:4] == b"GFX*"
        stock_gfxs[entry["name"]] = raw
        stock_chunks[entry["name"]] = chs
        print(f"  extracted {entry['name']}: {len(raw)} B, {len(chs)} chunks, sha256={hashlib.sha256(raw).hexdigest()[:16]}...")

    variants_root = ROOT / "variants"
    previews_root = ROOT / "previews"
    variants_root.mkdir(parents=True, exist_ok=True)
    previews_root.mkdir(parents=True, exist_ok=True)

    built_gfxs: dict[str, dict[str, bytes]] = {"vanilla": stock_gfxs}

    for var in VARIANTS:
        vid = var["id"]
        vdir = variants_root / vid
        vdir.mkdir(parents=True, exist_ok=True)
        print(f"\n=== Building {vid}: {var['title']} ===")
        built_gfxs[vid] = {}
        patch_records: list[dict[str, Any]] = []
        file_hashes: dict[str, str] = {}

        for entry in GFX_ENTRIES:
            gname = entry["name"]
            stock = stock_gfxs[gname]
            chs = stock_chunks[gname]
            patched, stats = patch_gfx(gname, stock, var)
            assert len(patched) == len(stock)
            (vdir / gname).write_bytes(patched)
            built_gfxs[vid][gname] = patched
            file_hashes[gname] = hashlib.sha256(patched).hexdigest()

            changed_chunks = 0
            for ch in chs:
                s0 = ch["dec_start"]
                s1 = s0 + ch["dec_len"]
                old_slice = stock[s0:s1]
                new_slice = patched[s0:s1]
                if old_slice == new_slice:
                    continue
                comp_raw = zopfli.zlib.compress(new_slice, numiterations=var["zopfli_iters"])
                if len(comp_raw) > ch["orig_comp_len"]:
                    # Retry with higher zopfli iterations!
                    comp_raw = zopfli.zlib.compress(new_slice, numiterations=80)
                if len(comp_raw) > ch["orig_comp_len"]:
                    raise RuntimeError(
                        f"{vid} {gname} chunk[{ch['index']}] compressed {len(comp_raw)} B > orig_comp_len {ch['orig_comp_len']} B!"
                    )
                spare = ch["orig_comp_len"] - len(comp_raw)
                # RFC 1951 exact-length padding keeps EVERY chunk's compressed byte length
                # and EVERY subsequent chunk's 16-byte aligned start offset 100% identical to vanilla!
                if spare in (1, 2, 3, 4, 8):
                    comp_raw = zlib.compress(new_slice, 9)
                    spare = ch["orig_comp_len"] - len(comp_raw)
                comp = pad_zlib_to_exact_length(comp_raw, ch["orig_comp_len"])
                assert len(comp) == ch["orig_comp_len"]
                assert zlib.decompress(comp) == new_slice
                # Verify exact Z_STREAM_END at orig_comp_len with zero trailing bytes in stream!
                d_chk = zlib.decompressobj()
                out_chk = d_chk.decompress(comp)
                assert out_chk == new_slice and d_chk.eof and d_chk.unused_data == b""
                changed_chunks += 1
                patch_records.append({
                    "gfx": gname,
                    "chunk_index": ch["index"],
                    "rpf_off": ch["rpf_off"],
                    "dec_start": s0,
                    "dec_len": ch["dec_len"],
                    "orig_comp_len": ch["orig_comp_len"],
                    "slot16_len": ch["slot16_len"],
                    "new_comp_len": len(comp),
                    "zopfli_raw_len": len(comp_raw),
                    "spare_bytes": spare,
                    "orig_dec_sha256": ch["orig_sha256"],
                    "new_dec_sha256": hashlib.sha256(new_slice).hexdigest(),
                    "comp_b64": base64.b64encode(comp).decode("ascii"),
                })
                print(
                    f"  {gname}[{ch['index']:2d}] @ {ch['rpf_off']:#010x}: "
                    f"orig={ch['orig_comp_len']} zopfli={len(comp_raw)} padded={len(comp)} (headroom={spare:+d} B)"
                )
            print(f"  -> {gname}: {stats['recolored_slots']} color slot(s), shapes={stats['edited_shapes']}, {changed_chunks} chunk(s) patched")

        manifest = {
            "mod": "ClearerCriminalProfile",
            "version": "1.0.0",
            "game_build": "1.0.2.1 (Xbox Series / VODKA)",
            "variant_id": vid,
            "title": var["title"],
            "subtitle": var["subtitle"],
            "stock_data_rpf_sha256": rpf_sha256,
            "stock_data_rpf_size": len(rpf_bytes),
            "gfx_sha256": file_hashes,
            "patch_count": len(patch_records),
            "total_patched_bytes_compressed": sum(r["new_comp_len"] for r in patch_records),
            "chunks": patch_records,
        }
        (vdir / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")

    # -----------------------------------------------------------------------
    # Generate visual verification sheets!
    # -----------------------------------------------------------------------
    print("\n=== Generating Visual Verification Sheets ===")
    _build_previews(built_gfxs, previews_root)
    print("ALL DONE!")
    return 0


def _build_previews(built_gfxs: dict[str, dict[str, bytes]], out_dir: pathlib.Path) -> None:
    try:
        font_lg = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 18)
        font_sm = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 13)
    except Exception:
        font_lg = ImageFont.load_default()
        font_sm = ImageFont.load_default()

    def get_sprites(vid: str):
        hb = built_gfxs[vid]["hud.gfx"]; hd, hs = sc.build_index(hb)
        gb = built_gfxs[vid]["generic_movie.gfx"]; gd, gs = sc.build_index(gb)
        mb = built_gfxs[vid]["map_scripted_movie.gfx"]; md, ms = sc.build_index(mb)
        tc = [c for c, n in hs.items() if n.endswith("TemperamentComp_VIEW")][0]
        gp = [c for c, n in gs.items() if "BlipTemperament05_VIEW" in n][0]
        gh = [c for c, n in gs.items() if "BlipTemperament04_VIEW" in n][0]
        mp = [c for c, n in ms.items() if "BlipTemperament05_VIEW" in n][0]
        ep = [c for c, n in hs.items() if n.endswith(".BlipEmojiTemperamentPositive")][0]
        return {
            "hud_prof": (hb, hd, tc, 8),
            "hud_hard": (hb, hd, tc, 7),
            "menu_prof": (gb, gd, gp, 0),
            "menu_hard": (gb, gd, gh, 0),
            "map_prof": (mb, md, mp, 0),
            "emoji_prof": (hb, hd, ep, 62),
            "hud_nod": (hb, hd, tc, 12),
        }

    rows_meta = [("vanilla", "Vanilla (Default)")] + [(v["id"], v["title"]) for v in VARIANTS]
    cols_meta = [
        ("hud_prof", "HUD: Professional"),
        ("hud_hard", "HUD: Hardened"),
        ("menu_prof", "Menu/Badge: Prof"),
        ("menu_hard", "Menu/Badge: Hard"),
        ("emoji_prof", "Pop-Up Emoji"),
        ("hud_prof_40", "40px Real Scale"),
    ]

    # 1. Comparison Matrix
    lw = 320; cw = 156; rh = 156; hh = 48
    W = lw + cw * len(cols_meta)
    H = hh + rh * len(rows_meta)
    sheet = Image.new("RGBA", (W, H), (18, 21, 28, 255))
    dr = ImageDraw.Draw(sheet)
    for ci, (_, ctitle) in enumerate(cols_meta):
        dr.text((lw + ci * cw + 12, 14), ctitle, fill=(220, 228, 240, 255), font=font_sm)
    for ri, (vid, rtitle) in enumerate(rows_meta):
        y0 = hh + ri * rh
        if ri % 2 == 1:
            dr.rectangle([0, y0, W, y0 + rh], fill=(24, 28, 36, 255))
        dr.text((14, y0 + 52), rtitle, fill=(240, 246, 255, 255), font=font_lg)
        sub = "Stock yellow vs orange" if vid == "vanilla" else next(v["subtitle"] for v in VARIANTS if v["id"] == vid)
        # Wrap subtitle cleanly onto 2 lines if long
        if len(sub) > 42:
            cut = sub.rfind(" ", 0, 42)
            dr.text((14, y0 + 80), sub[:cut], fill=(150, 165, 185, 255), font=font_sm)
            dr.text((14, y0 + 98), sub[cut + 1:], fill=(150, 165, 185, 255), font=font_sm)
        else:
            dr.text((14, y0 + 80), sub, fill=(150, 165, 185, 255), font=font_sm)
        sp = get_sprites(vid)
        bg = (30, 34, 42, 255)
        for ci, (ckey, _) in enumerate(cols_meta):
            x0 = lw + ci * cw
            if ckey == "hud_prof_40":
                im_p = sc.render_sprite(*sp["hud_prof"], size=40, bg=bg, fixed_box=None)
                im_h = sc.render_sprite(*sp["hud_hard"], size=40, bg=bg, fixed_box=None)
                sheet.alpha_composite(im_p, (x0 + 28, y0 + 58))
                sheet.alpha_composite(im_h, (x0 + 84, y0 + 58))
                dr.text((x0 + 34, y0 + 104), "Prof", fill=(180, 195, 215, 255), font=font_sm)
                dr.text((x0 + 88, y0 + 104), "Hard", fill=(180, 195, 215, 255), font=font_sm)
            else:
                im = sc.render_sprite(*sp[ckey], size=132, bg=bg, fixed_box=None)
                sheet.alpha_composite(im, (x0 + 12, y0 + 12))
    sheet.save(out_dir / "comparison_all_variants.png")
    print("  saved comparison_all_variants.png")

    # 2. Visibility over Vice City backgrounds (Recommended vs Vanilla)
    bgs = ["Vice City Sky", "Sunny Beach", "Neon Night", "Dark Pause UI"]
    rec_id = "02_ColorPlusPip_IceBlue_Recommended"
    v_sp = get_sprites("vanilla")
    r_sp = get_sprites(rec_id)
    o_sp = get_sprites("03_Colorblind_OkabeIto")
    BW, BH = 230, 134
    vis = Image.new("RGBA", (BW * len(bgs), 40 + BH * 3), (18, 21, 28, 255))
    dv = ImageDraw.Draw(vis)
    for bi, bname in enumerate(bgs):
        dv.text((bi * BW + 14, 12), bname, fill=(235, 240, 248, 255), font=font_sm)
        for ri, (label, sp) in enumerate([("Vanilla", v_sp), ("Rec", r_sp), ("Okabe-Ito", o_sp)]):
            y0 = 40 + ri * BH
            bg_img = make_bg(bname, BW - 10, BH - 10)
            p_im = sc.render_sprite(*sp["hud_prof"], size=80, bg=bg_img.crop((18, 10, 98, 90)), fixed_box=None)
            h_im = sc.render_sprite(*sp["hud_hard"], size=80, bg=bg_img.crop((122, 10, 202, 90)), fixed_box=None)
            bg_img.alpha_composite(p_im, (18, 10))
            bg_img.alpha_composite(h_im, (122, 10))
            db = ImageDraw.Draw(bg_img)
            db.rectangle([0, BH - 34, BW - 10, BH - 10], fill=(10, 12, 16, 195))
            db.text((8, BH - 30), f"{label}: Prof (L) vs Hard (R)", fill=(240, 245, 252, 255), font=font_sm)
            vis.alpha_composite(bg_img, (bi * BW + 5, y0 + 5))
    vis.save(out_dir / "visibility_backgrounds.png")
    print("  saved visibility_backgrounds.png")

    # 3. Colorblind Simulation (Normal, Protanopia, Deuteranopia, Tritanopia, Grayscale)
    modes = ["Normal", "Protanopia", "Deuteranopia", "Tritanopia", "Grayscale"]
    sets = [("Vanilla", v_sp), ("Ice Blue + Pip", r_sp), ("Okabe-Ito HC", o_sp)]
    CW, CH = 200, 130
    cb = Image.new("RGBA", (150 + CW * len(modes), 42 + CH * len(sets)), (18, 21, 28, 255))
    dc = ImageDraw.Draw(cb)
    for mi, mname in enumerate(modes):
        dc.text((150 + mi * CW + 14, 12), mname, fill=(235, 240, 248, 255), font=font_sm)
    for ri, (label, sp) in enumerate(sets):
        y0 = 42 + ri * CH
        dc.text((12, y0 + 52), label, fill=(240, 245, 255, 255), font=font_sm)
        pair = Image.new("RGBA", (CW - 12, CH - 12), (32, 36, 44, 255))
        im_p = sc.render_sprite(*sp["hud_prof"], size=82, bg=(32, 36, 44, 255), fixed_box=None)
        im_h = sc.render_sprite(*sp["hud_hard"], size=82, bg=(32, 36, 44, 255), fixed_box=None)
        pair.alpha_composite(im_p, (8, 16))
        pair.alpha_composite(im_h, (98, 16))
        for mi, mname in enumerate(modes):
            sim = sim_cb(pair, mname).convert("RGBA")
            cb.alpha_composite(sim, (150 + mi * CW + 6, y0 + 6))
    cb.save(out_dir / "colorblind_simulation.png")
    print("  saved colorblind_simulation.png")

    # 4. Head-Nod Animation Frame Strip (generic_movie BlipTemperament05 c249!)
    gb_r = built_gfxs[rec_id]["generic_movie.gfx"]; gd_r, _ = sc.build_index(gb_r)
    gb_v = built_gfxs["vanilla"]["generic_movie.gfx"]; gd_v, _ = sc.build_index(gb_v)
    frames = [0, 51, 60, 65, 69, 73, 77, 88, 98, 99]
    FW = 128
    anim = Image.new("RGBA", (110 + FW * len(frames), 34 + FW * 2), (18, 21, 28, 255))
    da = ImageDraw.Draw(anim)
    da.text((12, 74), "Vanilla", fill=(235, 240, 248, 255), font=font_sm)
    da.text((12, 74 + FW), "Rec + Pip", fill=(125, 211, 252, 255), font=font_sm)
    for fi, fr in enumerate(frames):
        da.text((110 + fi * FW + 34, 10), f"f{fr}", fill=(200, 210, 225, 255), font=font_sm)
        im_v = sc.render_sprite(gb_v, gd_v, 249, frame=fr, size=FW - 8, bg=(30, 34, 42, 255), fixed_box=(-34, 34, -36, 32))
        im_r = sc.render_sprite(gb_r, gd_r, 249, frame=fr, size=FW - 8, bg=(30, 34, 42, 255), fixed_box=(-34, 34, -36, 32))
        anim.alpha_composite(im_v, (110 + fi * FW + 4, 30))
        anim.alpha_composite(im_r, (110 + fi * FW + 4, 30 + FW))
    anim.save(out_dir / "animation_nod_frames.png")
    print("  saved animation_nod_frames.png")


if __name__ == "__main__":
    raise SystemExit(main())
