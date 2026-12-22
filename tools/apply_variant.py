"""Apply or uninstall a Clearer Criminal Profile variant onto VODKA's mods/g/data.rpf.

Safety guarantees:
- NEVER writes to <GameDir>\\data.rpf (read-only source only).
- Verifies stock data.rpf size and SHA-256 before building <VodkaDir>\\mods\\g\\data.rpf.
- Refuses to overwrite an unrelated pre-existing mods\\g\\data.rpf unless managed by
  .clearer-criminal-profile.json (or --force is passed explicitly).
- Writes atomically via a temporary file + os.replace so a crash never leaves a corrupt archive.
- Verifies every single patched chunk inflates cleanly to its exact SHA-256 after writing.
"""

from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import pathlib
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_GAME_DIR = pathlib.Path(r"C:\Grand Theft Auto VI\game")
DEFAULT_VODKA_DIR = pathlib.Path(r"C:\Users\Louis\AppData\Local\VODKA")
MARKER_NAME = ".clearer-criminal-profile.json"


def sha256_file(path: pathlib.Path) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(4 * 1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def list_variants() -> list[pathlib.Path]:
    vroot = ROOT / "variants"
    if not vroot.is_dir():
        return []
    return sorted(p for p in vroot.iterdir() if p.is_dir() and (p / "manifest.json").is_file())


def resolve_variant(spec: str) -> pathlib.Path:
    variants = list_variants()
    if not variants:
        raise SystemExit(f"No variants found under {ROOT / 'variants'}")
    s = spec.strip()
    if s.isdigit():
        idx = int(s)
        if 1 <= idx <= len(variants):
            return variants[idx - 1]
    sl = s.lower()
    for p in variants:
        if p.name.lower() == sl or p.name.lower().startswith(sl):
            return p
    # Fuzzy keyword aliases
    aliases = {
        "purist": "01_",
        "color-only": "01_",
        "recommended": "02_",
        "pip": "02_",
        "colorblind": "03_",
        "okabe": "03_",
        "emerald": "04_",
        "green": "04_",
    }
    for k, pref in aliases.items():
        if k in sl:
            for p in variants:
                if p.name.startswith(pref):
                    return p
    names = "\n  ".join(f"{i+1}: {p.name}" for i, p in enumerate(variants))
    raise SystemExit(f"Unknown variant '{spec}'. Available:\n  {names}")


def apply_manifest_to_bytes(stock_bytes: bytes, manifest: dict) -> tuple[bytes, int]:
    out = bytearray(stock_bytes)
    applied = 0
    for ch in manifest["chunks"]:
        off = ch["rpf_off"]
        orig_clen = ch["orig_comp_len"]
        slot16 = ch["slot16_len"]
        comp = base64.b64decode(ch["comp_b64"])
        if len(comp) != orig_clen:
            raise RuntimeError(
                f"{ch['gfx']}[{ch['chunk_index']}]: patch {len(comp)} B != orig_comp_len {orig_clen} B"
            )
        # Verify stock chunk matches expected decoded SHA-256 before overwriting!
        d_old = zlib.decompressobj()
        old_dec = d_old.decompress(out[off:off + slot16])
        if hashlib.sha256(old_dec).hexdigest() != ch["orig_dec_sha256"]:
            raise RuntimeError(
                f"Stock mismatch at {ch['gfx']}[{ch['chunk_index']}] ({off:#x}); aborting safely"
            )
        # Verify new chunk hits Z_STREAM_END at the exact orig_comp_len byte!
        d_chk = zlib.decompressobj()
        new_dec = d_chk.decompress(comp)
        if not d_chk.eof or d_chk.unused_data != b"" or len(new_dec) != ch["dec_len"]:
            raise RuntimeError(f"Patch exact-length stream check failed for {ch['gfx']}[{ch['chunk_index']}]")
        if hashlib.sha256(new_dec).hexdigest() != ch["new_dec_sha256"]:
            raise RuntimeError(f"Patch SHA-256 mismatch for {ch['gfx']}[{ch['chunk_index']}]")
        padded = comp + b"\x00" * (slot16 - len(comp))
        out[off:off + slot16] = padded
        applied += 1
    return bytes(out), applied


def cmd_status(args: argparse.Namespace) -> int:
    mods_g = pathlib.Path(args.vodka_dir) / "mods" / "g"
    target = mods_g / "data.rpf"
    marker = mods_g / MARKER_NAME
    if marker.is_file():
        info = json.loads(marker.read_text(encoding="utf-8"))
        print(f"Installed: YES ({info.get('variant_id')} - {info.get('title')})")
        print(f"Target:    {target} (exists={target.is_file()})")
        if target.is_file():
            cur_sha = sha256_file(target)
            print(f"Integrity: {'OK' if cur_sha == info.get('output_sha256') else 'MODIFIED EXTERNALLY'}")
    elif target.is_file():
        print(f"Installed: UNKNOWN (unmanaged {target} exists)")
    else:
        print("Installed: NO (vanilla stock data.rpf active)")
    return 0


def cmd_uninstall(args: argparse.Namespace) -> int:
    mods_g = pathlib.Path(args.vodka_dir) / "mods" / "g"
    target = mods_g / "data.rpf"
    marker = mods_g / MARKER_NAME
    if not marker.is_file():
        if target.is_file() and not args.force:
            raise SystemExit(
                f"Refusing to remove unmanaged {target} (no {MARKER_NAME} found). Use --force only if you are sure."
            )
        print("Nothing installed by Clearer Criminal Profile.")
        return 0
    if args.dry_run:
        print(f"[DRY RUN] Would remove {target} and {marker}")
        return 0
    if target.is_file():
        target.unlink()
        print(f"Removed {target}")
    marker.unlink()
    print(f"Removed {marker}")
    # Remove mods/g if empty
    try:
        if mods_g.is_dir() and not any(mods_g.iterdir()):
            mods_g.rmdir()
            print(f"Removed empty directory {mods_g}")
    except OSError:
        pass
    print("Uninstalled cleanly. Vanilla GTA VI icons restored.")
    return 0


def cmd_install(args: argparse.Namespace) -> int:
    vdir = resolve_variant(args.variant)
    manifest = json.loads((vdir / "manifest.json").read_text(encoding="utf-8"))
    game_rpf = pathlib.Path(args.game_dir) / "data.rpf"
    if not game_rpf.is_file():
        raise SystemExit(f"Stock data.rpf not found: {game_rpf}")

    mods_g = pathlib.Path(args.vodka_dir) / "mods" / "g"
    target = mods_g / "data.rpf"
    marker = mods_g / MARKER_NAME

    if target.is_file() and not marker.is_file() and not args.force:
        raise SystemExit(
            f"Refusing to overwrite unmanaged existing {target}. Remove/backup it or pass --force."
        )

    print(f"Selected variant: {manifest['variant_id']} — {manifest['title']}")
    print(f"Reading stock:    {game_rpf} (read-only)")
    stock_bytes = game_rpf.read_bytes()
    stock_sha = hashlib.sha256(stock_bytes).hexdigest()
    if stock_sha != manifest["stock_data_rpf_sha256"]:
        raise SystemExit(
            f"Stock data.rpf SHA-256 mismatch!\n"
            f"  Expected: {manifest['stock_data_rpf_sha256']}\n"
            f"  Found:    {stock_sha}\n"
            "This mod targets unmodified GTA VI 1.0.2.1 Xbox Series data.rpf."
        )

    patched_bytes, count = apply_manifest_to_bytes(stock_bytes, manifest)
    out_sha = hashlib.sha256(patched_bytes).hexdigest()
    print(f"Patched and verified {count} chunk(s); output size={len(patched_bytes)} B, sha256={out_sha[:16]}...")

    if args.dry_run:
        print(f"[DRY RUN] Would write {target} and {marker}")
        return 0

    mods_g.mkdir(parents=True, exist_ok=True)
    tmp_path = mods_g / "data.rpf.tmp"
    tmp_path.write_bytes(patched_bytes)
    os.replace(tmp_path, target)

    # Verify written file on disk
    disk_sha = sha256_file(target)
    if disk_sha != out_sha:
        target.unlink(missing_ok=True)
        raise SystemExit("Post-write SHA-256 verification failed; rolled back cleanly.")

    marker_data = {
        "mod": manifest["mod"],
        "version": manifest["version"],
        "variant_id": manifest["variant_id"],
        "title": manifest["title"],
        "output_sha256": out_sha,
        "stock_data_rpf_sha256": stock_sha,
        "patched_chunks": count,
    }
    marker.write_text(json.dumps(marker_data, indent=2), encoding="utf-8")

    print(f"Installed to:     {target}")
    print(f"Marker written:   {marker}")
    print("Restart GTA VI via VODKA to load the updated Criminal Profile icons.")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--game-dir", default=str(DEFAULT_GAME_DIR))
    ap.add_argument("--vodka-dir", default=str(DEFAULT_VODKA_DIR))
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_list = sub.add_parser("list", help="List available variants")
    p_status = sub.add_parser("status", help="Show install status")
    p_inst = sub.add_parser("install", help="Install or switch to a variant")
    p_inst.add_argument("variant", help="Variant index (1-4), id, or keyword (purist/recommended/colorblind/emerald)")
    p_inst.add_argument("--dry-run", action="store_true")
    p_inst.add_argument("--force", action="store_true")
    p_un = sub.add_parser("uninstall", help="Remove installed mod cleanly")
    p_un.add_argument("--dry-run", action="store_true")
    p_un.add_argument("--force", action="store_true")

    args = ap.parse_args()
    if args.cmd == "list":
        for i, p in enumerate(list_variants(), 1):
            m = json.loads((p / "manifest.json").read_text(encoding="utf-8"))
            print(f"  {i}. {m['variant_id']} — {m['title']}")
            print(f"     {m['subtitle']}")
        return 0
    if args.cmd == "status":
        return cmd_status(args)
    if args.cmd == "install":
        return cmd_install(args)
    if args.cmd == "uninstall":
        return cmd_uninstall(args)
    return 1


if __name__ == "__main__":
    raise SystemExit(main())
