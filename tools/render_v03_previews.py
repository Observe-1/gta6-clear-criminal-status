"""Generate ultra-sharp 8x-SSAA v0.3.0 preview sheets and README Hero Row Lineup
directly from the real C++ ClearerCriminalProfile.asi HD DefineShape3 GFx output.
"""

from __future__ import annotations

import math
import pathlib
import sys
from typing import Any

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import swf_codec as sc
import build_mod as bm

STOCK_DIR = pathlib.Path(r"C:\Users\Louis\.gemini\antigravity\brain\eb319cf9-eef6-43d1-bf38-af380ff29bd8\scratch\gfx")
HD_DIR = pathlib.Path(r"C:\Users\Louis\.gemini\antigravity\brain\eb319cf9-eef6-43d1-bf38-af380ff29bd8\scratch\hd_gfx")
OUT_DIR = ROOT / "previews"


def _flatten_hd(rec: dict[str, Any], x: float, y: float, steps: int = 24):
    if rec["t"] == "L":
        nx, ny = x + rec["dx"] / 20.0, y + rec["dy"] / 20.0
        return [(x, y), (nx, ny)], nx, ny
    cx, cy = x + rec["cdx"] / 20.0, y + rec["cdy"] / 20.0
    nx, ny = cx + rec["adx"] / 20.0, cy + rec["ady"] / 20.0
    pts = []
    for i in range(steps + 1):
        t = i / steps
        u = 1.0 - t
        pts.append((u * u * x + 2 * u * t * cx + t * t * nx, u * u * y + 2 * u * t * cy + t * t * ny))
    return pts, nx, ny


def _loops_hd(layer: dict[str, Any]):
    x = y = 0.0
    f0 = f1 = ls = 0
    by_f: dict[int, list[list[tuple[float, float]]]] = {}
    strokes = []
    for rec in layer["recs"]:
        if rec["t"] == "S":
            if rec["move"] is not None:
                x, y = rec["move"][0] / 20.0, rec["move"][1] / 20.0
            if rec["f0"] is not None:
                f0 = rec["f0"]
            if rec["f1"] is not None:
                f1 = rec["f1"]
            if rec["ls"] is not None:
                ls = rec["ls"]
        else:
            pts, x, y = _flatten_hd(rec, x, y, steps=24)
            if f0 > 0:
                by_f.setdefault(f0, []).append(pts)
            if f1 > 0:
                by_f.setdefault(f1, []).append(list(reversed(pts)))
            if ls > 0:
                strokes.append((pts, ls))

    res = {}
    for fid, segs in by_f.items():
        used = [False] * len(segs)

        def kpt(pt):
            return (round(pt[0] * 10), round(pt[1] * 10))

        # Index both start and end for robust loop closure (fixes c1282 multi-style seam)
        sm: dict[tuple[int, int], list[int]] = {}
        for i, s in enumerate(segs):
            sm.setdefault(kpt(s[0]), []).append(i)
        lps = []
        for i in range(len(segs)):
            if used[i]:
                continue
            used[i] = True
            lp = list(segs[i])
            for _ in range(len(segs) + 16):
                if kpt(lp[-1]) == kpt(lp[0]) and len(lp) > 2:
                    break
                cands = [j for j in sm.get(kpt(lp[-1]), []) if not used[j]]
                if not cands:
                    break
                j = cands[0]
                used[j] = True
                lp.extend(segs[j][1:])
            if len(lp) >= 3:
                lps.append(lp)
        res[fid] = lps
    return res, strokes


def render_hd(
    buf: bytes,
    defs: dict,
    cid: int,
    frame: int = 0,
    size: int = 256,
    bg: tuple[int, int, int, int] | Image.Image = (0, 0, 0, 0),
    ssaa: int = 6,
    pad_frac: float = 0.80,
    fixed_box: tuple[float, float, float, float] | None = None,
) -> Image.Image:
    items = sc._collect_frame(buf, defs, cid, (1, 0, 0, 1, 0, 0), frame)
    if fixed_box is not None:
        minx, maxx, miny, maxy = fixed_box
    else:
        xs, ys = [], []
        for sh, m in items:
            b = sh["bounds"]
            for bx in (b[0] / 20.0, b[1] / 20.0):
                for by in (b[2] / 20.0, b[3] / 20.0):
                    tx, ty = sc._apply_mat(m, bx, by)
                    xs.append(tx)
                    ys.append(ty)
        if not xs:
            return bg.resize((size, size)) if isinstance(bg, Image.Image) else Image.new("RGBA", (size, size), bg)
        minx, maxx, miny, maxy = min(xs), max(xs), min(ys), max(ys)

    w = max(1.0, maxx - minx)
    h = max(1.0, maxy - miny)
    S = size * ssaa
    sc_f = (S * pad_frac) / max(w, h)
    ox = S / 2 - (minx + maxx) / 2 * sc_f
    oy = S / 2 - (miny + maxy) / 2 * sc_f

    if isinstance(bg, Image.Image):
        canvas = bg.convert("RGBA").resize((S, S), Image.LANCZOS)
    else:
        canvas = Image.new("RGBA", (S, S), bg)

    for sh, m in items:
        for ly in sh["layers"]:
            lps_by_f, strokes = _loops_hd(ly)
            for fid, lps in sorted(lps_by_f.items()):
                if not (1 <= fid <= len(ly["fills"])):
                    continue
                fst = ly["fills"][fid - 1]
                if fst["kind"] == "solid":
                    col = fst["rgba"]
                elif fst["kind"] == "grad" and fst["stops"]:
                    col = fst["stops"][len(fst["stops"]) // 2][1]
                else:
                    continue
                if col[3] == 0:
                    continue
                polys = [
                    [(sc._apply_mat(m, px, py)[0] * sc_f + ox, sc._apply_mat(m, px, py)[1] * sc_f + oy) for px, py in lp]
                    for lp in lps
                ]
                if len(polys) == 1:
                    ov = Image.new("RGBA", (S, S), (0, 0, 0, 0))
                    ImageDraw.Draw(ov).polygon(polys[0], fill=col)
                    canvas = Image.alpha_composite(canvas, ov)
                else:
                    # Smooth XOR even-odd mask (computed at 6x-8x SSAA for silk edges!)
                    acc = np.zeros((S, S), dtype=np.uint8)
                    for poly in polys:
                        pm = Image.new("L", (S, S), 0)
                        ImageDraw.Draw(pm).polygon(poly, fill=255)
                        acc ^= np.asarray(pm, dtype=np.uint8)
                    ov = Image.new("RGBA", (S, S), (0, 0, 0, 0))
                    ov.paste(col, mask=Image.fromarray(acc, "L"))
                    canvas = Image.alpha_composite(canvas, ov)

            if strokes:
                ov = Image.new("RGBA", (S, S), (0, 0, 0, 0))
                od = ImageDraw.Draw(ov)
                for pts, ls in strokes:
                    if 1 <= ls <= len(ly["lines"]):
                        ln = ly["lines"][ls - 1]
                        col = ln["rgba"]
                        lw = ln["w"] / 20.0
                        if lw <= 0 or col[3] == 0:
                            continue
                        tpts = [(sc._apply_mat(m, px, py)[0] * sc_f + ox, sc._apply_mat(m, px, py)[1] * sc_f + oy) for px, py in pts]
                        width = max(1, int(round(lw * max(abs(m[0]), abs(m[3])) * sc_f)))
                        od.line(tpts, fill=col, width=width, joint="curve")
                        # Rounded end caps (matches Scaleform default round cap!)
                        r_cap = width * 0.5
                        if r_cap >= 1.0:
                            for ep in (tpts[0], tpts[-1]):
                                od.ellipse([ep[0] - r_cap, ep[1] - r_cap, ep[0] + r_cap, ep[1] + r_cap], fill=col)
                canvas = Image.alpha_composite(canvas, ov)

    return canvas.resize((size, size), Image.LANCZOS)


def make_studio_bg(W: int, H: int) -> Image.Image:
    y = np.linspace(0, 1, H, dtype=np.float32)[:, None]
    x = np.linspace(0, 1, W, dtype=np.float32)[None, :]
    # Sleek Vice City dark charcoal-navy backdrop with subtle ambient cyan & sunset bokeh
    r = 14 + 8 * (1 - y) + 38 * np.exp(-((x - 0.14) ** 2 * 5.0 + (y - 0.85) ** 2 * 8.0)) + 28 * np.exp(-((x - 0.90) ** 2 * 6.0 + (y - 0.22) ** 2 * 7.0))
    g = 18 + 10 * (1 - y) + 26 * np.exp(-((x - 0.50) ** 2 * 3.8 + (y - 0.48) ** 2 * 5.0)) + 12 * np.exp(-((x - 0.88) ** 2 * 7.0 + (y - 0.22) ** 2 * 8.0))
    b = 28 + 16 * (1 - y) + 52 * np.exp(-((x - 0.50) ** 2 * 3.2 + (y - 0.46) ** 2 * 4.5)) + 34 * np.exp(-((x - 0.15) ** 2 * 5.5 + (y - 0.85) ** 2 * 8.0))
    rgb = np.stack([np.clip(r, 0, 255), np.clip(g, 0, 255), np.clip(b, 0, 255)], axis=-1).astype(np.uint8)
    return Image.fromarray(rgb, "RGB").convert("RGBA")


def add_radial_glow(canvas: Image.Image, cx: int, cy: int, rad: int, rgb: tuple[int, int, int], strength: float):
    glow = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse([cx - rad, cy - rad, cx + rad, cy + rad], fill=(*rgb, int(255 * strength)))
    glow = glow.filter(ImageFilter.GaussianBlur(radius=rad * 0.48))
    return Image.alpha_composite(canvas, glow)


def main() -> int:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    font_title = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 28)
    font_sub = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 15)
    font_card = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 16)
    font_hex = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 13)
    font_tag = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 11)
    font_lg = ImageFont.truetype(r"C:\Windows\Fonts\segoeuib.ttf", 17)
    font_sm = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 13)

    def load_pack(folder: str | None):
        if folder is None:
            hb = (STOCK_DIR / "gfx_51_11786000.gfx").read_bytes()
            gb = (STOCK_DIR / "gfx_50_1176f000.gfx").read_bytes()
        else:
            hb = (HD_DIR / folder / "hud.gfx").read_bytes()
            gb = (HD_DIR / folder / "generic_movie.gfx").read_bytes()
        hd, hs = sc.build_index(hb)
        gd, gs = sc.build_index(gb)
        tc = [c for c, n in hs.items() if n.endswith("TemperamentComp_VIEW")][0]
        gp = [c for c, n in gs.items() if "BlipTemperament05_VIEW" in n][0]
        gh = [c for c, n in gs.items() if "BlipTemperament04_VIEW" in n][0]
        return {
            "hud_prof": (hb, hd, tc, 8),
            "hud_hard": (hb, hd, tc, 7),
            "menu_prof": (gb, gd, gp, 0),
            "menu_hard": (gb, gd, gh, 0),
            "emoji_prof": (hb, hd, 742, 0),
        }

    packs = {
        "vanilla": load_pack(None),
        "01_ColorOnly_IceBlue": load_pack("01_ColorOnly_IceBlue"),
        "02_ColorPlusPip_IceBlue_Recommended": load_pack("02_ColorPlusPip_IceBlue_Recommended"),
        "03_Colorblind_OkabeIto": load_pack("03_Colorblind_OkabeIto"),
        "04_Emerald_Green_Bonus": load_pack("04_Emerald_Green_Bonus"),
    }

    # 1. HERO LINEUP BANNER (all 5 real HD icons in ONE clean horizontal row for README.md!)
    W, H = 1480, 480
    hero = make_studio_bg(W, H)

    items = [
        ("vanilla",                             "Vanilla",           "#FFDE98",          (255, 222, 152), "Default yellow",       None),
        ("01_ColorOnly_IceBlue",                "Color-Only",        "#38BDF8",          (56, 189, 248),  "Ice Blue · Purist",    None),
        ("02_ColorPlusPip_IceBlue_Recommended", "HD Ice Blue",       "#38BDF8 + Badge",  (56, 189, 248),  "Smooth rim & sheen",   "RECOMMENDED"),
        ("03_Colorblind_OkabeIto",              "Okabe-Ito HC",      "#56B4E9 + Badge",  (86, 180, 233),  "Colorblind safe",      None),
        ("04_Emerald_Green_Bonus",              "Emerald Green",     "#34D399 + Badge",  (52, 211, 153),  "Alt positive cue",     None),
    ]

    # Ambient glows behind icons
    card_w = 248
    gap = 28
    total_w = len(items) * card_w + (len(items) - 1) * gap
    x_start = (W - total_w) // 2
    card_y0, card_y1 = 112, 434

    for idx, (pid, title, hx, glow_rgb, desc, pill) in enumerate(items):
        cx = x_start + idx * (card_w + gap) + card_w // 2
        glow_str = 0.24 if pill else 0.11
        hero = add_radial_glow(hero, cx, 228, 96 if pill else 78, glow_rgb, glow_str)

    hd_draw = ImageDraw.Draw(hero)
    hd_draw.text((W // 2, 34), "Clearer Criminal Profile  ·  v0.3 HD Vector Icons", font=font_title, fill=(241, 245, 249, 255), anchor="ma")
    hd_draw.text((W // 2, 72), "Rendered directly from the live Scaleform GFx DefineShape3 vectors (6× supersampled) — zero curve loss, 4K scalable", font=font_sub, fill=(148, 163, 184, 255), anchor="ma")

    # Subtle glass cards + real HD sprites
    glass = Image.new("RGBA", (W, H), (0, 0, 0, 0))
    gl_d = ImageDraw.Draw(glass)
    for idx, (pid, title, hx, glow_rgb, desc, pill) in enumerate(items):
        x0 = x_start + idx * (card_w + gap)
        x1 = x0 + card_w
        border_col = (*glow_rgb, 155) if pill else (71, 85, 105, 95)
        fill_col = (18, 26, 40, 175) if pill else (17, 23, 34, 130)
        gl_d.rounded_rectangle([x0, card_y0, x1, card_y1], radius=18, fill=fill_col, outline=border_col, width=2 if pill else 1)
        if pill:
            pw, ph = 112, 22
            px0 = (x0 + x1 - pw) // 2
            gl_d.rounded_rectangle([px0, card_y0 - 11, px0 + pw, card_y0 + 11], radius=11, fill=(14, 116, 144, 245), outline=(125, 211, 252, 255), width=1)
            gl_d.text(((x0 + x1) // 2, card_y0), pill, font=font_tag, fill=(240, 249, 255, 255), anchor="mm")
    hero = Image.alpha_composite(hero, glass)
    hd_draw = ImageDraw.Draw(hero)

    for idx, (pid, title, hx, glow_rgb, desc, pill) in enumerate(items):
        x0 = x_start + idx * (card_w + gap)
        cx = x0 + card_w // 2
        icon = render_hd(*packs[pid]["hud_prof"], size=184, bg=(0, 0, 0, 0), ssaa=6, pad_frac=0.82, fixed_box=None)
        hero.alpha_composite(icon, (cx - 92, 134))
        hd_draw = ImageDraw.Draw(hero)
        hd_draw.text((cx, 344), title, font=font_card, fill=(248, 250, 252, 255), anchor="ma")
        hd_draw.text((cx, 370), hx, font=font_hex, fill=(*glow_rgb, 255), anchor="ma")
        hd_draw.text((cx, 396), desc, font=font_sm, fill=(148, 163, 184, 255), anchor="ma")

    # Small footnote comparing against vanilla Hardened
    hd_draw.text((W // 2, 452), "Hardened remains warm orange (#F97316 / Vermilion #D55E00 in Okabe-Ito) for unmistakable hue + silhouette separation in peripheral vision.", font=font_sm, fill=(116, 131, 152, 255), anchor="ma")
    hero_path = OUT_DIR / "hd_icons_lineup.png"
    hero.save(hero_path)
    print("Saved", hero_path, hero.size, hero_path.stat().st_size)

    # 2. UPDATED COMPARISON MATRIX (6x SSAA, fixed Menu Hard loop, real c742 Pop-Up Emoji!)
    rows_meta = [
        ("vanilla", "Vanilla (Default)", "Stock yellow vs orange"),
        ("01_ColorOnly_IceBlue", "Color-Only (Purist)", "Ice Blue #38BDF8 | Fine crisp rim"),
        ("02_ColorPlusPip_IceBlue_Recommended", "HD Color + Pill Badge", "Ice Blue #38BDF8 + 16-arc badge (Rec)"),
        ("03_Colorblind_OkabeIto", "Colorblind High-Contrast", "Okabe-Ito Sky vs Vermilion + Badge"),
        ("04_Emerald_Green_Bonus", "Emerald Green + Badge", "Emerald #34D399 + 16-arc badge"),
    ]
    cols_meta = [
        ("hud_prof", "HUD: Professional"),
        ("hud_hard", "HUD: Hardened"),
        ("menu_prof", "Menu/Badge: Prof"),
        ("menu_hard", "Menu/Badge: Hard"),
        ("emoji_prof", "Pop-Up Emoji Ring"),
        ("hud_40", "40px Real Scale"),
    ]
    lw, cw, rh, hh = 326, 156, 156, 48
    sheet = Image.new("RGBA", (lw + cw * len(cols_meta), hh + rh * len(rows_meta)), (15, 19, 27, 255))
    dr = ImageDraw.Draw(sheet)
    for ci, (_, ctitle) in enumerate(cols_meta):
        dr.text((lw + ci * cw + cw // 2, 24), ctitle, fill=(216, 226, 240, 255), font=font_sm, anchor="mm")
    for ri, (vid, rtitle, sub) in enumerate(rows_meta):
        y0 = hh + ri * rh
        if ri % 2 == 1:
            dr.rectangle([0, y0, sheet.width, y0 + rh], fill=(21, 26, 36, 255))
        dr.text((16, y0 + 54), rtitle, fill=(244, 248, 255, 255), font=font_lg)
        dr.text((16, y0 + 82), sub, fill=(148, 163, 184, 255), font=font_sm)
        sp = packs[vid]
        bg = (28, 33, 44, 255)
        for ci, (ckey, _) in enumerate(cols_meta):
            x0 = lw + ci * cw
            if ckey == "hud_40":
                im_p = render_hd(*sp["hud_prof"], size=44, bg=bg, ssaa=8, pad_frac=0.84)
                im_h = render_hd(*sp["hud_hard"], size=44, bg=bg, ssaa=8, pad_frac=0.84)
                sheet.alpha_composite(im_p, (x0 + 24, y0 + 52))
                sheet.alpha_composite(im_h, (x0 + 84, y0 + 52))
                dr.text((x0 + 46, y0 + 106), "Prof", fill=(180, 195, 215, 255), font=font_sm, anchor="ma")
                dr.text((x0 + 106, y0 + 106), "Hard", fill=(180, 195, 215, 255), font=font_sm, anchor="ma")
            else:
                im = render_hd(*sp[ckey], size=134, bg=bg, ssaa=6, pad_frac=0.82)
                sheet.alpha_composite(im, (x0 + 11, y0 + 11))
    cmp_path = OUT_DIR / "comparison_all_variants.png"
    sheet.save(cmp_path)
    print("Saved", cmp_path, sheet.size, cmp_path.stat().st_size)

    # 3. VISIBILITY ACROSS BACKGROUNDS (HD 6x SSAA)
    bgs = ["Vice City Sky", "Sunny Beach", "Neon Night", "Dark Pause UI"]
    v_sp = packs["vanilla"]
    r_sp = packs["02_ColorPlusPip_IceBlue_Recommended"]
    o_sp = packs["03_Colorblind_OkabeIto"]
    BW, BH = 236, 140
    vis = Image.new("RGBA", (BW * len(bgs), 40 + BH * 3), (15, 19, 27, 255))
    dv = ImageDraw.Draw(vis)
    for bi, bname in enumerate(bgs):
        dv.text((bi * BW + BW // 2, 20), bname, fill=(235, 240, 248, 255), font=font_sm, anchor="mm")
        for ri, (label, sp) in enumerate([("Vanilla", v_sp), ("v0.3 HD + Badge", r_sp), ("Okabe-Ito HC", o_sp)]):
            y0 = 40 + ri * BH
            bg_img = bm.make_bg(bname, BW - 10, BH - 10)
            p_im = render_hd(*sp["hud_prof"], size=84, bg=bg_img.crop((18, 10, 102, 94)), ssaa=6, pad_frac=0.82)
            h_im = render_hd(*sp["hud_hard"], size=84, bg=bg_img.crop((124, 10, 208, 94)), ssaa=6, pad_frac=0.82)
            bg_img.alpha_composite(p_im, (18, 10))
            bg_img.alpha_composite(h_im, (124, 10))
            db = ImageDraw.Draw(bg_img)
            db.rectangle([0, BH - 34, BW - 10, BH - 10], fill=(10, 12, 18, 205))
            db.text((8, BH - 30), f"{label}: Prof (L) vs Hard (R)", fill=(240, 245, 252, 255), font=font_sm)
            vis.alpha_composite(bg_img, (bi * BW + 5, y0 + 5))
    vis_path = OUT_DIR / "visibility_backgrounds.png"
    vis.save(vis_path)
    print("Saved", vis_path)

    # 4. COLORBLIND SIMULATION (HD 6x SSAA)
    modes = ["Normal", "Protanopia", "Deuteranopia", "Tritanopia", "Grayscale"]
    sets = [("Vanilla", v_sp), ("v0.3 HD + Badge", r_sp), ("Okabe-Ito HC", o_sp)]
    CW, CH = 204, 134
    cb = Image.new("RGBA", (156 + CW * len(modes), 42 + CH * len(sets)), (15, 19, 27, 255))
    dc = ImageDraw.Draw(cb)
    for mi, mname in enumerate(modes):
        dc.text((156 + mi * CW + CW // 2, 21), mname, fill=(235, 240, 248, 255), font=font_sm, anchor="mm")
    for ri, (label, sp) in enumerate(sets):
        y0 = 42 + ri * CH
        dc.text((14, y0 + 56), label, fill=(240, 245, 255, 255), font=font_sm)
        pair = Image.new("RGBA", (CW - 12, CH - 12), (28, 33, 44, 255))
        im_p = render_hd(*sp["hud_prof"], size=86, bg=(28, 33, 44, 255), ssaa=6, pad_frac=0.82)
        im_h = render_hd(*sp["hud_hard"], size=86, bg=(28, 33, 44, 255), ssaa=6, pad_frac=0.82)
        pair.alpha_composite(im_p, (8, 16))
        pair.alpha_composite(im_h, (98, 16))
        for mi, mname in enumerate(modes):
            cb.alpha_composite(bm.sim_cb(pair, mname).convert("RGBA"), (156 + mi * CW + 6, y0 + 6))
    cb_path = OUT_DIR / "colorblind_simulation.png"
    cb.save(cb_path)
    print("Saved", cb_path)

    # 5. HEAD-NOD ANIMATION STRIP (HD 6x SSAA)
    gb_r = (HD_DIR / "02_ColorPlusPip_IceBlue_Recommended" / "generic_movie.gfx").read_bytes()
    gd_r, _ = sc.build_index(gb_r)
    gb_v = (STOCK_DIR / "gfx_50_1176f000.gfx").read_bytes()
    gd_v, _ = sc.build_index(gb_v)
    frames = [0, 51, 60, 65, 69, 73, 77, 88, 98, 99]
    FW = 128
    anim = Image.new("RGBA", (118 + FW * len(frames), 34 + FW * 2), (15, 19, 27, 255))
    da = ImageDraw.Draw(anim)
    da.text((14, 78), "Vanilla", fill=(235, 240, 248, 255), font=font_sm)
    da.text((14, 78 + FW), "v0.3 HD", fill=(125, 211, 252, 255), font=font_sm)
    for fi, fr in enumerate(frames):
        da.text((118 + fi * FW + FW // 2, 14), f"f{fr}", fill=(200, 210, 225, 255), font=font_sm, anchor="mm")
        im_v = render_hd(gb_v, gd_v, 249, frame=fr, size=FW - 8, bg=(28, 33, 44, 255), ssaa=4, fixed_box=(-36, 36, -38, 36))
        im_r = render_hd(gb_r, gd_r, 249, frame=fr, size=FW - 8, bg=(28, 33, 44, 255), ssaa=4, fixed_box=(-36, 36, -38, 36))
        anim.alpha_composite(im_v, (118 + fi * FW + 4, 30))
        anim.alpha_composite(im_r, (118 + fi * FW + 4, 30 + FW))
    anim_path = OUT_DIR / "animation_nod_frames.png"
    anim.save(anim_path)
    print("Saved", anim_path)

    # 6. v0.2/v0.3 REASON OVERLAY PREVIEW (using the new HD v0.3 icon!)
    hud_r = (HD_DIR / "02_ColorPlusPip_IceBlue_Recommended" / "hud.gfx").read_bytes()
    hdr_d, hdr_s = sc.build_index(hud_r)
    tc_r = [c for c, n in hdr_s.items() if n.endswith("TemperamentComp_VIEW")][0]
    font_hdr = ImageFont.truetype(r"C:\Windows\Fonts\seguisb.ttf", 15)
    font_row = ImageFont.truetype(r"C:\Windows\Fonts\segoeui.ttf", 14)

    def draw_mock_scene(bg_name: str, header: str, accent_rgb, lines, frame_idx: int):
        MW, MH = 560, 230
        scene = bm.make_bg(bg_name, MW, MH)
        ic = render_hd(hud_r, hdr_d, tc_r, frame=frame_idx, size=68, bg=scene.crop((MW-94, MH-94, MW-26, MH-26)), ssaa=6, pad_frac=0.82)
        scene.alpha_composite(ic, (MW - 94, MH - 94))
        tmp = ImageDraw.Draw(scene)
        pad_x, pad_y, g = 12, 8, 5
        hw, hh = tmp.textbbox((0, 0), header, font=font_hdr)[2:]
        lws = [tmp.textbbox((0, 0), ln, font=font_row)[2] for ln in lines]
        lhs = [tmp.textbbox((0, 0), ln, font=font_row)[3] for ln in lines]
        bw = max([hw] + lws) + pad_x * 2 + 12
        bh = pad_y * 2 + hh + 6 + sum(lhs) + g * max(0, len(lines) - 1)
        bx = MW - 34 - bw
        by = MH - 108 - bh
        ov = Image.new("RGBA", (MW, MH), (0, 0, 0, 0))
        od = ImageDraw.Draw(ov)
        opacity = 0.72
        ba_max = int(255 * 0.46 * opacity)
        gx0 = bx - 22
        gw = (bx + bw) - gx0
        for dx in range(int(gw)):
            t = dx / max(1, gw - 1)
            od.line([(gx0 + dx, by), (gx0 + dx, by + bh)], fill=(8, 10, 15, int(ba_max * (t ** 1.15))))
        od.rounded_rectangle([bx + bw - 2, by + 3, bx + bw, by + bh - 3], radius=1, fill=(*accent_rgb, int(255 * opacity * 0.9)))
        tx, cy = bx + bw - pad_x, by + pad_y
        hcol = (int(accent_rgb[0] * 0.55 + 115), int(accent_rgb[1] * 0.55 + 115), int(accent_rgb[2] * 0.55 + 115))
        od.text((tx + 1, cy + 1), header, font=font_hdr, fill=(0, 0, 0, int(255 * opacity * 0.72)), anchor="ra")
        od.text((tx, cy), header, font=font_hdr, fill=(*hcol, int(255 * opacity * 0.98)), anchor="ra")
        cy += hh + 7
        for i, ln in enumerate(lines):
            rf = 1.0 if i == 0 else max(0.72, 1.0 - i * 0.07)
            od.text((tx + 1, cy + 1), ln, font=font_row, fill=(0, 0, 0, int(255 * opacity * 0.68 * rf)), anchor="ra")
            od.text((tx, cy), ln, font=font_row, fill=(237, 242, 250, int(255 * opacity * 0.92 * rf)), anchor="ra")
            cy += lhs[i] + g
        out = Image.alpha_composite(scene, ov)
        dr2 = ImageDraw.Draw(out)
        dr2.rectangle([0, 0, MW, 24], fill=(12, 14, 20, 205))
        dr2.text((10, 4), f"{bg_name}  ·  v0.3 HD icon + faded reason list", font=font_sm, fill=(215, 224, 238, 255))
        return out

    p1 = draw_mock_scene("Neon Night", "Hardened → Professional", (56, 189, 248), ["• Stealth / quiet approach  (+2.5)", "• Evaded law / heat cleared  (+1.0)", "• Non-lethal / melee takedown  (+0.5)"], 8)
    p2 = draw_mock_scene("Vice City Sky", "Professional · Recent factors", (56, 189, 248), ["• Witness avoided / kept clean  (+1.5)", "• Stealth / quiet approach  (+2.0)", "• Low-profile law encounter  (+0.5)"], 8)
    p3 = draw_mock_scene("Sunny Beach", "Hardened · Recent factors", (249, 115, 22), ["• Lethal force / gunfire  (-2.0)", "• Wanted level escalated  (-1.5)", "• Witness reported crime  (-1.0)"], 7)
    sh = Image.new("RGBA", (560 * 2 + 24, 230 * 2 + 76), (15, 19, 27, 255))
    sd = ImageDraw.Draw(sh)
    sd.text((16, 14), "v0.3 HD Icon + Faded Reason Overlay — Bottom-Right HUD Preview", font=font_lg, fill=(235, 242, 252, 255))
    sd.text((16, 36), "Shows why the icon appeared on automatic shifts/events and D-pad Right holds (mock layout using real patched v0.3 sprites).", font=font_sm, fill=(148, 163, 184, 255))
    sh.alpha_composite(p1, (8, 62))
    sh.alpha_composite(p2, (560 + 16, 62))
    sh.alpha_composite(p3, (8, 230 + 70))
    lx, ly = 560 + 16, 230 + 70
    sd.rectangle([lx, ly, lx + 560, ly + 230], fill=(22, 27, 37, 255), outline=(45, 55, 72, 255), width=1)
    tx, ty = lx + 20, ly + 20
    sd.text((tx, ty), "What's New in v0.3.0 (HD Vectors)", font=font_hdr, fill=(125, 211, 252, 255)); ty += 30
    for b in [
        "• Upgrades DefineShape2 -> DefineShape3 (full RGBA alpha)",
        "• Zero destructive curve simplification (100% original Béziers)",
        "• 16-arc silk-smooth circular pill badge + soft drop shadow",
        "• Subtle upper glass sheen + rounded optically-centered checkmark",
        "• Sleek fine rim contour (eliminates lumpy horns on menu badge)",
        "• Legacy diamond still selectable via pip.style = \"diamond\"",
        "• Deployed to both VODKA and LarpMoreBetter (LMB 0.8.1)",
    ]:
        sd.text((tx, ty), b, font=font_sm, fill=(215, 224, 238, 255)); ty += 22
    ov_path = OUT_DIR / "v02_reason_overlay_preview.png"
    sh.save(ov_path)
    print("Saved", ov_path)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
