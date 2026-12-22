"""End-to-end verification suite for Clearer Criminal Profile."""

from __future__ import annotations

import base64
import hashlib
import json
import pathlib
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import apply_variant as av
import build_mod as bm
import swf_codec as sc

GAME_DATA_RPF = pathlib.Path(r"C:\Grand Theft Auto VI\game\data.rpf")


def check_swf_structure(buf: bytes, label: str) -> None:
    assert buf[:4] == b"GFX*", f"{label}: bad signature {buf[:4]!r}"
    declared = struct.unpack_from("<I", buf, 4)[0]
    assert declared == len(buf), f"{label}: FileLength {declared} != actual {len(buf)}"
    tags = sc.parse_swf_tags(buf)
    assert tags[-1][0] == 0, f"{label}: missing End tag (0)"
    # Verify last tag ends exactly at EOF
    last_tid, _hpos, pos, tl = tags[-1]
    assert pos + tl == len(buf), f"{label}: End tag at {pos + tl} != EOF {len(buf)}"


def check_no_collateral_changes(stock: bytes, patched: bytes, gname: str, is_colorblind: bool) -> None:
    s_defs, s_syms = sc.build_index(stock)
    p_defs, p_syms = sc.build_index(patched)
    assert s_syms == p_syms, f"{gname}: SymbolClass table changed!"
    assert set(s_defs.keys()) == set(p_defs.keys()), f"{gname}: character IDs changed!"

    # Verify DoABC (tag 82) and every non-shape tag is 100% byte-identical!
    s_tags = sc.parse_swf_tags(stock)
    p_tags = sc.parse_swf_tags(patched)
    assert len(s_tags) == len(p_tags), f"{gname}: tag count changed!"
    for (st, sh, sp, sl), (pt, ph, pp, pl) in zip(s_tags, p_tags):
        assert (st, sh, sp, sl) == (pt, ph, pp, pl), f"{gname}: tag boundary shifted at {sh:#x}!"
        if st not in (2, 22, 32, 83, 46, 84):
            assert stock[sp:sp + sl] == patched[sp:sp + sl], f"{gname}: non-shape tag {st} modified at {sp:#x}!"

    # Verify Violent, Psycho, and Irredeemable sprites are 100% byte-identical (except shared clip/dark-ring shapes untouched!)
    if gname == "hud.gfx":
        untouched_syms = [
            "BlipEmojiTemperamentNegative",
            "BlipEmojiTemperamentVeryNegative",
            "BlipEmojiTemperamentIrredeemableTicker",
            "BlipEmojiRelationshipPositive",
            "BlipEmojiRelationshipVeryPositive",
            "BlipEmojiRelationshipNegative",
            "BlipEmojiRelationshipVeryNegative",
        ]
        if not is_colorblind:
            untouched_syms.append("BlipEmojiTemperamentSmallNegative")
        for sname in untouched_syms:
            cid = [c for c, n in s_syms.items() if n.endswith("." + sname)][0]
            for scid in sc.transitive_shapes(stock, s_defs, cid):
                if s_defs[scid][0] == 39:
                    continue
                _, _, p0, l0 = s_defs[scid]
                assert stock[p0:p0 + l0] == patched[p0:p0 + l0], f"{gname}: untouched {sname} shape c{scid} changed!"
        # Also verify TComp frames for Violent/Psycho/Irredeemable (f1,3,6,9,10,13,15,17,18,19,21,22) untouched!
        tc = [c for c, n in s_syms.items() if n.endswith("TemperamentComp_VIEW")][0]
        check_frames = [1, 3, 6, 9, 10, 13, 15, 17, 18, 19, 21, 22]
        if not is_colorblind:
            check_frames.extend([4, 7, 11, 16])
        for fr in check_frames:
            for scid in sc.transitive_shapes(stock, s_defs, tc, fr):
                _, _, p0, l0 = s_defs[scid]
                assert stock[p0:p0 + l0] == patched[p0:p0 + l0], f"{gname}: TComp frame {fr} shape c{scid} changed!"
    else:
        untouched_sufs = ["01", "03", "Irredeemable"]
        if not is_colorblind:
            untouched_sufs.append("04")
        for suf in untouched_sufs:
            cid = [c for c, n in s_syms.items() if f"BlipTemperament{suf}_VIEW" in n][0]
            for scid in sc.transitive_shapes(stock, s_defs, cid):
                _, _, p0, l0 = s_defs[scid]
                assert stock[p0:p0 + l0] == patched[p0:p0 + l0], f"{gname}: BlipTemperament{suf} shape c{scid} changed!"

    # Verify every changed DefineShape round-trips cleanly!
    changed_shapes = 0
    for cid, (tid, _hpos, pos, tl) in s_defs.items():
        if stock[pos:pos + tl] != patched[pos:pos + tl]:
            if tid in (2, 22, 32, 83):
                rep = sc.parse_shape_layers(patched, tid, pos, tl)
                assert rep["cid"] == cid
            changed_shapes += 1
    assert changed_shapes > 0, f"{gname}: no shapes were modified!"


def main() -> int:
    print("Loading stock data.rpf (read-only)...")
    rpf_bytes = GAME_DATA_RPF.read_bytes()
    stock_sha = hashlib.sha256(rpf_bytes).hexdigest()

    stock_gfxs = {}
    for entry in bm.GFX_ENTRIES:
        raw, _ = bm.extract_gfx_chunks(rpf_bytes, entry["rpf_off"], entry["dlen"])
        check_swf_structure(raw, f"stock/{entry['name']}")
        stock_gfxs[entry["name"]] = raw

    variants = av.list_variants()
    assert len(variants) == 4, f"Expected 4 variants, got {len(variants)}"

    for vdir in variants:
        manifest = json.loads((vdir / "manifest.json").read_text(encoding="utf-8"))
        vid = manifest["variant_id"]
        is_cb = "colorblind" in vid.lower()
        print(f"\nVerifying {vid} ...")
        assert manifest["stock_data_rpf_sha256"] == stock_sha

        # 1. Check standalone .gfx files
        for entry in bm.GFX_ENTRIES:
            gname = entry["name"]
            p = (vdir / gname).read_bytes()
            assert hashlib.sha256(p).hexdigest() == manifest["gfx_sha256"][gname]
            check_swf_structure(p, f"{vid}/{gname}")
            check_no_collateral_changes(stock_gfxs[gname], p, gname, is_cb)

        # 2. Apply full chunk-delta manifest in memory to stock data.rpf & re-extract all 3 GFx movies!
        patched_rpf, count = av.apply_manifest_to_bytes(rpf_bytes, manifest)
        assert len(patched_rpf) == len(rpf_bytes), f"{vid}: data.rpf size changed!"
        assert count == manifest["patch_count"]

        for entry in bm.GFX_ENTRIES:
            gname = entry["name"]
            re_extracted, _ = bm.extract_gfx_chunks(patched_rpf, entry["rpf_off"], entry["dlen"])
            expected = (vdir / gname).read_bytes()
            assert re_extracted == expected, f"{vid}: re-extracted {gname} != built {gname}!"

        # 3. Verify NO bytes outside the patched chunk slots changed anywhere in the 481 MB data.rpf!
        allowed_ranges = sorted((c["rpf_off"], c["rpf_off"] + c["slot16_len"]) for c in manifest["chunks"])
        cur = 0
        for s, e in allowed_ranges:
            assert patched_rpf[cur:s] == rpf_bytes[cur:s], f"{vid}: unexpected byte change before {s:#x}!"
            cur = e
        assert patched_rpf[cur:] == rpf_bytes[cur:], f"{vid}: unexpected byte change after {cur:#x}!"

        # 4. Verify input_icons.gfx (TrueKeys / stock) untouched!
        ii_stock, _ = bm.extract_gfx_chunks(rpf_bytes, 0x117D7000, 28148)
        ii_patch, _ = bm.extract_gfx_chunks(patched_rpf, 0x117D7000, 28148)
        assert ii_stock == ii_patch, f"{vid}: input_icons.gfx was altered!"

        print(f"  PASS: {vid} ({count} chunk(s), exact size, zero collateral bytes, clean SWF round-trip)")

    # 5. Check preview sheets exist and are non-empty PNGs
    for fn in ["comparison_all_variants.png", "visibility_backgrounds.png", "colorblind_simulation.png", "animation_nod_frames.png"]:
        pp = ROOT / "previews" / fn
        assert pp.is_file() and pp.stat().st_size > 10_000, f"Missing/tiny preview {pp}"
    print("\nALL VERIFICATION CHECKS PASSED 100%!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
