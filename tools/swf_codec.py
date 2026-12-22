"""Complete SWF/GFx Shape1-4, MorphShape1-2, and Sprite toolkit.

Supports:
- Parsing full SWF/GFx tag streams without modifying DoABC or unknown GFx tags.
- Full multi-layer (StateNewStyles) DefineShape1/2/3/4 parsing AND exact-spec re-encoding.
- Exact byte-length matching via SWF-spec edge NumBits adjustment (zero trailing garbage).
- Color offset extraction for DefineShape1-4 and DefineMorphShape1-2.
- Supersampled PNG rasterizer (with clip-depth skipping and even-odd XOR fills).
"""

from __future__ import annotations

import struct
from typing import Any

from PIL import Image, ImageChops, ImageDraw


# ---------------------------------------------------------------------------
# Bit reader / writer
# ---------------------------------------------------------------------------

class BitReader:
    __slots__ = ("d", "byte", "bit")

    def __init__(self, data: bytes | bytearray, pos: int = 0) -> None:
        self.d = data
        self.byte = pos
        self.bit = 0

    def align(self) -> None:
        if self.bit:
            self.byte += 1
            self.bit = 0

    def ub(self, n: int) -> int:
        v = 0
        for _ in range(n):
            v = (v << 1) | ((self.d[self.byte] >> (7 - self.bit)) & 1)
            self.bit += 1
            if self.bit == 8:
                self.bit = 0
                self.byte += 1
        return v

    def sb(self, n: int) -> int:
        if n == 0:
            return 0
        v = self.ub(n)
        return v - (1 << n) if (v & (1 << (n - 1))) else v

    def u8(self) -> int:
        self.align()
        v = self.d[self.byte]
        self.byte += 1
        return v

    def u16(self) -> int:
        self.align()
        v = struct.unpack_from("<H", self.d, self.byte)[0]
        self.byte += 2
        return v

    def u32(self) -> int:
        self.align()
        v = struct.unpack_from("<I", self.d, self.byte)[0]
        self.byte += 4
        return v

    def rect_twips(self) -> tuple[int, int, int, int]:
        self.align()
        nb = self.ub(5)
        r = (self.sb(nb), self.sb(nb), self.sb(nb), self.sb(nb))
        self.align()
        return r

    def rect(self) -> tuple[float, float, float, float]:
        a, b, c, d = self.rect_twips()
        return (a / 20.0, b / 20.0, c / 20.0, d / 20.0)

    def matrix_raw(self) -> bytes:
        self.align()
        start = self.byte
        if self.ub(1):
            nb = self.ub(5)
            self.sb(nb)
            self.sb(nb)
        if self.ub(1):
            nb = self.ub(5)
            self.sb(nb)
            self.sb(nb)
        nb = self.ub(5)
        self.sb(nb)
        self.sb(nb)
        self.align()
        return bytes(self.d[start:self.byte])

    def matrix(self) -> tuple[float, float, float, float, float, float]:
        self.align()
        sx = sy = 1.0
        if self.ub(1):
            nb = self.ub(5)
            sx = self.sb(nb) / 65536.0
            sy = self.sb(nb) / 65536.0
        r0 = r1 = 0.0
        if self.ub(1):
            nb = self.ub(5)
            r0 = self.sb(nb) / 65536.0
            r1 = self.sb(nb) / 65536.0
        nb = self.ub(5)
        tx = self.sb(nb) / 20.0
        ty = self.sb(nb) / 20.0
        self.align()
        return (sx, r0, r1, sy, tx, ty)

    def rgba(self, has_alpha: bool) -> tuple[int, int, int, int]:
        r = self.u8()
        g = self.u8()
        b = self.u8()
        a = self.u8() if has_alpha else 255
        return (r, g, b, a)

    def rgb_off(self, has_alpha: bool) -> tuple[int, tuple[int, int, int, int], bool]:
        self.align()
        off = self.byte
        col = self.rgba(has_alpha)
        return (off, col, has_alpha)


class BitWriter:
    __slots__ = ("buf", "cur", "bits")

    def __init__(self) -> None:
        self.buf = bytearray()
        self.cur = 0
        self.bits = 0

    def align(self) -> None:
        if self.bits:
            self.buf.append(self.cur << (8 - self.bits))
            self.cur = 0
            self.bits = 0

    def ub(self, val: int, n: int) -> None:
        if n == 0:
            return
        val &= (1 << n) - 1
        for i in range(n - 1, -1, -1):
            self.cur = (self.cur << 1) | ((val >> i) & 1)
            self.bits += 1
            if self.bits == 8:
                self.buf.append(self.cur)
                self.cur = 0
                self.bits = 0

    def sb(self, val: int, n: int) -> None:
        if n == 0:
            return
        self.ub(val, n)

    def u8(self, v: int) -> None:
        self.align()
        self.buf.append(v & 0xFF)

    def u16(self, v: int) -> None:
        self.align()
        self.buf.extend(struct.pack("<H", v & 0xFFFF))

    def raw(self, b: bytes | bytearray) -> None:
        self.align()
        self.buf.extend(b)

    def rect_twips(self, r: tuple[int, int, int, int]) -> None:
        self.align()
        nb = max(_sb_bits(v) for v in r)
        self.ub(nb, 5)
        for v in r:
            self.sb(v, nb)
        self.align()

    def rgba(self, col: tuple[int, int, int, int], has_alpha: bool) -> None:
        self.u8(col[0])
        self.u8(col[1])
        self.u8(col[2])
        if has_alpha:
            self.u8(col[3])

    def to_bytes(self) -> bytes:
        self.align()
        return bytes(self.buf)

    def bit_len(self) -> int:
        return len(self.buf) * 8 + self.bits


def _ub_bits(v: int) -> int:
    return 0 if v <= 0 else v.bit_length()


def _sb_bits(v: int) -> int:
    if v == 0:
        return 1
    if v > 0:
        return v.bit_length() + 1
    return (-v - 1).bit_length() + 1


# ---------------------------------------------------------------------------
# SWF tag parsing & indexing
# ---------------------------------------------------------------------------

def parse_swf_tags(buf: bytes | bytearray) -> list[tuple[int, int, int, int]]:
    """Return list of (tag_id, tag_header_pos, payload_pos, payload_len)."""
    nb = buf[8] >> 3
    pos = 8 + (5 + 4 * nb + 7) // 8 + 4
    tags: list[tuple[int, int, int, int]] = []
    while pos + 2 <= len(buf):
        hdr_pos = pos
        tc = struct.unpack_from("<H", buf, pos)[0]
        pos += 2
        tid = tc >> 6
        tl = tc & 0x3F
        if tl == 0x3F:
            tl = struct.unpack_from("<I", buf, pos)[0]
            pos += 4
        tags.append((tid, hdr_pos, pos, tl))
        pos += tl
        if tid == 0:
            break
    return tags


def build_index(buf: bytes | bytearray) -> tuple[dict[int, tuple[int, int, int, int]], dict[int, str]]:
    defs: dict[int, tuple[int, int, int, int]] = {}
    syms: dict[int, str] = {}
    for tid, hpos, pos, tl in parse_swf_tags(buf):
        if tid in (2, 22, 32, 83, 46, 84, 39):
            cid = struct.unpack_from("<H", buf, pos)[0]
            defs[cid] = (tid, hpos, pos, tl)
        elif tid == 76:
            cnt = struct.unpack_from("<H", buf, pos)[0]
            p = pos + 2
            for _ in range(cnt):
                cid = struct.unpack_from("<H", buf, p)[0]
                p += 2
                end = buf.index(0, p)
                syms[cid] = buf[p:end].decode("utf-8", "replace")
                p = end + 1
    return defs, syms


def transitive_shapes(buf: bytes | bytearray, defs: dict, cid: int, target_frame: int | None = None) -> set[int]:
    out: set[int] = set()
    seen: set[tuple[int, int | None]] = set()
    stack: list[tuple[int, int | None]] = [(cid, target_frame)]
    while stack:
        c, tf = stack.pop()
        if (c, tf) in seen or c not in defs:
            continue
        seen.add((c, tf))
        tid, _hpos, pos, tl = defs[c]
        if tid == 39:
            p = pos + 4
            end = pos + tl
            fr = 0
            while p + 2 <= end:
                tc = struct.unpack_from("<H", buf, p)[0]
                p += 2
                t = tc >> 6
                l = tc & 0x3F
                if l == 0x3F:
                    l = struct.unpack_from("<I", buf, p)[0]
                    p += 4
                if t == 0:
                    break
                elif t == 1:
                    fr += 1
                elif t in (26, 70):
                    if tf is None or fr == tf:
                        fl = buf[p]
                        off = p + (3 if t == 26 else 4)
                        if t == 70 and (buf[p + 1] & 0x10):
                            off = buf.index(0, off) + 1
                        if fl & 2:
                            stack.append((struct.unpack_from("<H", buf, off)[0], None))
                p += l
        else:
            out.add(c)
    return out


# ---------------------------------------------------------------------------
# Color offset discovery (DefineShape1-4 and DefineMorphShape1-2)
# ---------------------------------------------------------------------------

def collect_color_offsets(buf: bytes | bytearray, tid: int, pos: int, tl: int) -> list[tuple[int, tuple[int, int, int, int], bool, str]]:
    br = BitReader(buf, pos)
    br.u16()
    cols: list[tuple[int, tuple[int, int, int, int], bool, str]] = []
    if tid in (2, 22, 32, 83):
        ver = {2: 1, 22: 2, 32: 3, 83: 4}[tid]
        ha = ver >= 3
        br.rect_twips()
        if ver == 4:
            br.rect_twips()
            br.u8()

        def rf() -> None:
            cnt = br.u8()
            if cnt == 0xFF and ver >= 2:
                cnt = br.u16()
            for _ in range(cnt):
                ft = br.u8()
                if ft == 0:
                    cols.append((*br.rgb_off(ha), "fill"))
                elif ft in (0x10, 0x12, 0x13):
                    br.matrix_raw()
                    br.align()
                    n = br.u8() & 0x0F
                    for _s in range(n):
                        br.u8()
                        cols.append((*br.rgb_off(ha), "grad"))
                    if ft == 0x13:
                        br.u16()
                elif ft in (0x40, 0x41, 0x42, 0x43):
                    br.u16()
                    br.matrix_raw()

        def rl() -> None:
            cnt = br.u8()
            if cnt == 0xFF and ver >= 2:
                cnt = br.u16()
            for _ in range(cnt):
                br.u16()
                if ver == 4:
                    f1 = br.u8()
                    f2 = br.u8()
                    if (f2 & 3) == 2:
                        br.u16()
                    if f1 & 8:
                        ft = br.u8()
                        if ft == 0:
                            cols.append((*br.rgb_off(True), "line"))
                        elif ft in (0x10, 0x12, 0x13):
                            br.matrix_raw()
                            br.align()
                            n = br.u8() & 0x0F
                            for _s in range(n):
                                br.u8()
                                cols.append((*br.rgb_off(True), "line_grad"))
                            if ft == 0x13:
                                br.u16()
                        else:
                            br.u16()
                            br.matrix_raw()
                    else:
                        cols.append((*br.rgb_off(True), "line"))
                else:
                    cols.append((*br.rgb_off(ha), "line"))

        rf()
        rl()
        nbf = br.ub(4)
        nbl = br.ub(4)
        while br.byte < pos + tl:
            if not br.ub(1):
                fl = br.ub(5)
                if fl == 0:
                    break
                if fl & 1:
                    mb = br.ub(5)
                    br.sb(mb)
                    br.sb(mb)
                if fl & 2:
                    br.ub(nbf)
                if fl & 4:
                    br.ub(nbf)
                if fl & 8:
                    br.ub(nbl)
                if fl & 16:
                    br.align()
                    rf()
                    rl()
                    nbf = br.ub(4)
                    nbl = br.ub(4)
            else:
                st = br.ub(1)
                nb = br.ub(4) + 2
                if st:
                    if br.ub(1):
                        br.sb(nb)
                        br.sb(nb)
                    else:
                        br.ub(1)
                        br.sb(nb)
                else:
                    for _ in range(4):
                        br.sb(nb)
    elif tid in (46, 84):
        ver = 1 if tid == 46 else 2
        br.rect_twips()
        br.rect_twips()
        if ver == 2:
            br.rect_twips()
            br.rect_twips()
            br.u8()
        br.u32()
        cnt = br.u8()
        if cnt == 0xFF:
            cnt = br.u16()
        for _ in range(cnt):
            ft = br.u8()
            if ft == 0:
                cols.append((*br.rgb_off(True), "m_fill0"))
                cols.append((*br.rgb_off(True), "m_fill1"))
            elif ft in (0x10, 0x12, 0x13):
                br.matrix_raw()
                br.matrix_raw()
                br.align()
                n = br.u8()
                for _s in range(n):
                    br.u8()
                    cols.append((*br.rgb_off(True), "m_grad0"))
                    br.u8()
                    cols.append((*br.rgb_off(True), "m_grad1"))
                if ft == 0x13:
                    br.u16()
                    br.u16()
            else:
                br.u16()
                br.matrix_raw()
                br.matrix_raw()
        lc = br.u8()
        if lc == 0xFF:
            lc = br.u16()
        for _ in range(lc):
            br.u16()
            br.u16()
            if ver == 2:
                f1 = br.u8()
                f2 = br.u8()
                if (f2 & 3) == 2:
                    br.u16()
                if f1 & 8:
                    ft = br.u8()
                    if ft == 0:
                        cols.append((*br.rgb_off(True), "m_line0"))
                        cols.append((*br.rgb_off(True), "m_line1"))
                    elif ft in (0x10, 0x12, 0x13):
                        br.matrix_raw()
                        br.matrix_raw()
                        br.align()
                        n = br.u8()
                        for _s in range(n):
                            br.u8()
                            cols.append((*br.rgb_off(True), "m_lgrad0"))
                            br.u8()
                            cols.append((*br.rgb_off(True), "m_lgrad1"))
                        if ft == 0x13:
                            br.u16()
                            br.u16()
                    else:
                        br.u16()
                        br.matrix_raw()
                        br.matrix_raw()
                else:
                    cols.append((*br.rgb_off(True), "m_line0"))
                    cols.append((*br.rgb_off(True), "m_line1"))
            else:
                cols.append((*br.rgb_off(True), "m_line0"))
                cols.append((*br.rgb_off(True), "m_line1"))
    return cols


# ---------------------------------------------------------------------------
# Full multi-layer DefineShape1/2/3/4 parse + serialize (twips integer exact)
# ---------------------------------------------------------------------------

def parse_shape_layers(buf: bytes | bytearray, tid: int, pos: int, tl: int) -> dict[str, Any]:
    ver = {2: 1, 22: 2, 32: 3, 83: 4}[tid]
    ha = ver >= 3
    br = BitReader(buf, pos)
    cid = br.u16()
    bounds = br.rect_twips()
    edge_bounds = None
    shape4_flags = None
    if ver == 4:
        edge_bounds = br.rect_twips()
        shape4_flags = br.u8()

    def rf() -> list[dict[str, Any]]:
        fc = br.u8()
        if fc == 0xFF and ver >= 2:
            fc = br.u16()
        fills: list[dict[str, Any]] = []
        for _ in range(fc):
            ft = br.u8()
            if ft == 0:
                fills.append({"kind": "solid", "rgba": br.rgba(ha)})
            elif ft in (0x10, 0x12, 0x13):
                mraw = br.matrix_raw()
                br.align()
                sp = br.u8()
                n = sp & 0x0F
                stops = [(br.u8(), br.rgba(ha)) for _s in range(n)]
                focal = br.u16() if ft == 0x13 else None
                fills.append({"kind": "grad", "ft": ft, "sp": sp, "mraw": mraw, "stops": stops, "focal": focal})
            elif ft in (0x40, 0x41, 0x42, 0x43):
                bid = br.u16()
                mraw = br.matrix_raw()
                fills.append({"kind": "bmp", "ft": ft, "bid": bid, "mraw": mraw})
            else:
                raise ValueError(f"Unsupported fill type {ft:#x}")
        return fills

    def rl() -> list[dict[str, Any]]:
        lc = br.u8()
        if lc == 0xFF and ver >= 2:
            lc = br.u16()
        lines: list[dict[str, Any]] = []
        for _ in range(lc):
            w = br.u16()
            if ver == 4:
                f1 = br.u8()
                f2 = br.u8()
                miter = br.u16() if (f2 & 3) == 2 else None
                if f1 & 8:
                    raise ValueError("Line fill style not supported in encoder")
                col = br.rgba(True)
                lines.append({"w": w, "f1": f1, "f2": f2, "miter": miter, "rgba": col})
            else:
                lines.append({"w": w, "rgba": br.rgba(ha)})
        return lines

    layers: list[dict[str, Any]] = []
    cur: dict[str, Any] = {"fills": rf(), "lines": rl(), "recs": []}
    nbf = br.ub(4)
    nbl = br.ub(4)
    x = 0
    y = 0
    while True:
        if not br.ub(1):
            fl = br.ub(5)
            if fl == 0:
                break
            move = None
            f0 = None
            f1 = None
            ls = None
            if fl & 1:
                mb = br.ub(5)
                x = br.sb(mb)
                y = br.sb(mb)
                move = (x, y)
            if fl & 2:
                f0 = br.ub(nbf)
            if fl & 4:
                f1 = br.ub(nbf)
            if fl & 8:
                ls = br.ub(nbl)
            if fl & 16:
                layers.append(cur)
                br.align()
                cur = {"fills": rf(), "lines": rl(), "recs": []}
                nbf = br.ub(4)
                nbl = br.ub(4)
                continue
            cur["recs"].append({"t": "S", "move": move, "f0": f0, "f1": f1, "ls": ls})
        else:
            st = br.ub(1)
            nb = br.ub(4) + 2
            if st:
                if br.ub(1):
                    dx = br.sb(nb)
                    dy = br.sb(nb)
                else:
                    if br.ub(1):
                        dx = 0
                        dy = br.sb(nb)
                    else:
                        dx = br.sb(nb)
                        dy = 0
                cur["recs"].append({"t": "L", "dx": dx, "dy": dy})
                x += dx
                y += dy
            else:
                cdx = br.sb(nb)
                cdy = br.sb(nb)
                adx = br.sb(nb)
                ady = br.sb(nb)
                cur["recs"].append({"t": "Q", "cdx": cdx, "cdy": cdy, "adx": adx, "ady": ady})
                x += cdx + adx
                y += cdy + ady
    layers.append(cur)
    br.align()
    return {
        "cid": cid,
        "tid": tid,
        "ver": ver,
        "bounds": bounds,
        "edge_bounds": edge_bounds,
        "shape4_flags": shape4_flags,
        "layers": layers,
    }


def _write_styles(bw: BitWriter, ver: int, fills: list[dict], lines: list[dict]) -> None:
    ha = ver >= 3
    if len(fills) >= 0xFF and ver >= 2:
        bw.u8(0xFF)
        bw.u16(len(fills))
    else:
        bw.u8(len(fills))
    for f in fills:
        if f["kind"] == "solid":
            bw.u8(0x00)
            bw.rgba(f["rgba"], ha)
        elif f["kind"] == "grad":
            bw.u8(f["ft"])
            bw.raw(f["mraw"])
            bw.u8((f["sp"] & 0xF0) | len(f["stops"]))
            for rat, col in f["stops"]:
                bw.u8(rat)
                bw.rgba(col, ha)
            if f["ft"] == 0x13:
                bw.u16(f["focal"])
        elif f["kind"] == "bmp":
            bw.u8(f["ft"])
            bw.u16(f["bid"])
            bw.raw(f["mraw"])

    if len(lines) >= 0xFF and ver >= 2:
        bw.u8(0xFF)
        bw.u16(len(lines))
    else:
        bw.u8(len(lines))
    for ln in lines:
        bw.u16(ln["w"])
        if ver == 4:
            bw.u8(ln["f1"])
            bw.u8(ln["f2"])
            if (ln["f2"] & 3) == 2:
                bw.u16(ln["miter"])
            bw.rgba(ln["rgba"], True)
        else:
            bw.rgba(ln["rgba"], ha)


def encode_shape_layers(shape: dict[str, Any], target_len: int | None = None) -> bytes:
    """Encode a shape dict to valid SWF DefineShape payload bytes.

    If target_len is given and the optimal encoding is shorter than target_len,
    validly widens NumBits fields of edge/move records so the emitted SWF bitstream
    fills target_len byte-for-byte with ZERO trailing padding bytes!
    """
    ver = shape["ver"]
    layers = shape["layers"]

    # Collect min bit widths for each record across layers
    # We'll support optional extra_bits per edge record (up to max nb=17) to match target_len cleanly!
    def build_with_extras(edge_extras: dict[tuple[int, int], int], move_extras: dict[tuple[int, int], int]) -> bytes:
        bw = BitWriter()
        bw.u16(shape["cid"])
        bw.rect_twips(shape["bounds"])
        if ver == 4:
            bw.rect_twips(shape["edge_bounds"])
            bw.u8(shape["shape4_flags"])
        for li, ly in enumerate(layers):
            fills = ly["fills"]
            lines = ly["lines"]
            nbf = _ub_bits(len(fills))
            nbl = _ub_bits(len(lines))
            if li > 0:
                bw.ub(0, 1)
                bw.ub(0x10, 5)  # StateNewStyles
                bw.align()
            _write_styles(bw, ver, fills, lines)
            bw.ub(nbf, 4)
            bw.ub(nbl, 4)
            for ri, rec in enumerate(ly["recs"]):
                if rec["t"] == "S":
                    fl = 0
                    if rec["move"] is not None:
                        fl |= 1
                    if rec["f0"] is not None:
                        fl |= 2
                    if rec["f1"] is not None:
                        fl |= 4
                    if rec["ls"] is not None:
                        fl |= 8
                    bw.ub(0, 1)
                    bw.ub(fl, 5)
                    if fl & 1:
                        mx, my = rec["move"]
                        mb = max(_sb_bits(mx), _sb_bits(my)) + move_extras.get((li, ri), 0)
                        if mx == 0 and my == 0 and move_extras.get((li, ri), 0) == 0:
                            mb = 0
                        mb = min(31, mb)
                        bw.ub(mb, 5)
                        if mb:
                            bw.sb(mx, mb)
                            bw.sb(my, mb)
                    if fl & 2:
                        bw.ub(rec["f0"], nbf)
                    if fl & 4:
                        bw.ub(rec["f1"], nbf)
                    if fl & 8:
                        bw.ub(rec["ls"], nbl)
                elif rec["t"] == "L":
                    dx, dy = rec["dx"], rec["dy"]
                    min_nb = max(2, _sb_bits(dx), _sb_bits(dy))
                    nb = min(17, min_nb + edge_extras.get((li, ri), 0))
                    bw.ub(1, 1)
                    bw.ub(1, 1)  # straight
                    bw.ub(nb - 2, 4)
                    if dx != 0 and dy != 0:
                        bw.ub(1, 1)  # general
                        bw.sb(dx, nb)
                        bw.sb(dy, nb)
                    elif edge_extras.get((li, ri), 0) > 0 and (dx == 0 or dy == 0):
                        # still valid to use general form when widening!
                        bw.ub(1, 1)
                        bw.sb(dx, nb)
                        bw.sb(dy, nb)
                    else:
                        bw.ub(0, 1)
                        if dx == 0:
                            bw.ub(1, 1)
                            bw.sb(dy, nb)
                        else:
                            bw.ub(0, 1)
                            bw.sb(dx, nb)
                elif rec["t"] == "Q":
                    cdx, cdy, adx, ady = rec["cdx"], rec["cdy"], rec["adx"], rec["ady"]
                    min_nb = max(2, _sb_bits(cdx), _sb_bits(cdy), _sb_bits(adx), _sb_bits(ady))
                    nb = min(17, min_nb + edge_extras.get((li, ri), 0))
                    bw.ub(1, 1)
                    bw.ub(0, 1)  # curved
                    bw.ub(nb - 2, 4)
                    bw.sb(cdx, nb)
                    bw.sb(cdy, nb)
                    bw.sb(adx, nb)
                    bw.sb(ady, nb)
        bw.ub(0, 6)  # EndShapeRecord
        return bw.to_bytes()

    edge_extras: dict[tuple[int, int], int] = {}
    move_extras: dict[tuple[int, int], int] = {}
    out = build_with_extras(edge_extras, move_extras)
    if target_len is None or len(out) == target_len:
        return out
    if len(out) > target_len:
        raise ValueError(f"Encoded shape cid={shape['cid']} is {len(out)} B > target {target_len} B (+{len(out)-target_len} B)")

    # Widen bit widths smoothly in round-robin until exact target_len is reached!
    # Every byte added is 100% valid SWF spec edge/move encoding (zero trailing bytes).
    edge_keys = [(li, ri) for li, ly in enumerate(layers) for ri, r in enumerate(ly["recs"]) if r["t"] in ("L", "Q")]
    move_keys = [(li, ri) for li, ly in enumerate(layers) for ri, r in enumerate(ly["recs"]) if r["t"] == "S" and r["move"] is not None]
    for _pass in range(20):
        for k in edge_keys:
            if len(out) == target_len:
                return out
            li, ri = k
            rec = layers[li]["recs"][ri]
            if rec["t"] == "L":
                min_nb = max(2, _sb_bits(rec["dx"]), _sb_bits(rec["dy"]))
            else:
                min_nb = max(2, _sb_bits(rec["cdx"]), _sb_bits(rec["cdy"]), _sb_bits(rec["adx"]), _sb_bits(rec["ady"]))
            cur_ex = edge_extras.get(k, 0)
            if min_nb + cur_ex >= 17:
                continue
            edge_extras[k] = cur_ex + 1
            cand = build_with_extras(edge_extras, move_extras)
            if len(cand) <= target_len:
                out = cand
            else:
                edge_extras[k] = cur_ex
        for k in move_keys:
            if len(out) == target_len:
                return out
            li, ri = k
            mx, my = layers[li]["recs"][ri]["move"]
            min_mb = max(_sb_bits(mx), _sb_bits(my))
            cur_ex = move_extras.get(k, 0)
            if min_mb + cur_ex >= 31:
                continue
            move_extras[k] = cur_ex + 1
            cand = build_with_extras(edge_extras, move_extras)
            if len(cand) <= target_len:
                out = cand
            else:
                move_extras[k] = cur_ex
        if len(out) == target_len:
            return out
    raise ValueError(f"Could not pad shape cid={shape['cid']} from {len(out)} to {target_len} B")


# ---------------------------------------------------------------------------
# Sprite renderer (full multi-layer + clip_depth + even-odd XOR!)
# ---------------------------------------------------------------------------

def _flatten_edge(rec: dict[str, Any], x: float, y: float, steps: int = 8) -> tuple[list[tuple[float, float]], float, float]:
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


def _parse_morph_for_render(buf: bytes | bytearray, tid: int, pos: int, tl: int) -> dict[str, Any]:
    ver = 1 if tid == 46 else 2
    br = BitReader(buf, pos)
    cid = br.u16()
    b0 = br.rect_twips()
    br.rect_twips()
    if ver == 2:
        br.rect_twips()
        br.rect_twips()
        br.u8()
    br.u32()
    fc = br.u8()
    if fc == 0xFF:
        fc = br.u16()
    fills = []
    for _ in range(fc):
        ft = br.u8()
        if ft == 0:
            c0 = br.rgba(True)
            br.rgba(True)
            fills.append({"kind": "solid", "rgba": c0})
        elif ft in (0x10, 0x12, 0x13):
            mraw = br.matrix_raw()
            br.matrix_raw()
            br.align()
            n = br.u8()
            stops = []
            for _s in range(n):
                r0 = br.u8()
                c0 = br.rgba(True)
                br.u8()
                br.rgba(True)
                stops.append((r0, c0))
            if ft == 0x13:
                br.u16()
                br.u16()
            fills.append({"kind": "grad", "ft": ft, "sp": n, "mraw": mraw, "stops": stops, "focal": None})
        else:
            br.u16()
            br.matrix_raw()
            br.matrix_raw()
            fills.append({"kind": "bmp"})
    lc = br.u8()
    if lc == 0xFF:
        lc = br.u16()
    lines = []
    for _ in range(lc):
        w0 = br.u16()
        br.u16()
        if ver == 2:
            f1 = br.u8()
            f2 = br.u8()
            if (f2 & 3) == 2:
                br.u16()
            if f1 & 8:
                ft = br.u8()
                c0 = br.rgba(True) if ft == 0 else (255, 0, 255, 255)
                if ft == 0:
                    br.rgba(True)
            else:
                c0 = br.rgba(True)
                br.rgba(True)
        else:
            c0 = br.rgba(True)
            br.rgba(True)
        lines.append({"w": w0, "rgba": c0})
    br.align()
    nbf = br.ub(4)
    nbl = br.ub(4)
    recs = []
    x = y = 0
    while br.byte < pos + tl:
        if not br.ub(1):
            fl = br.ub(5)
            if fl == 0:
                break
            move = f0 = f1 = ls = None
            if fl & 1:
                mb = br.ub(5)
                x = br.sb(mb)
                y = br.sb(mb)
                move = (x, y)
            if fl & 2:
                f0 = br.ub(nbf)
            if fl & 4:
                f1 = br.ub(nbf)
            if fl & 8:
                ls = br.ub(nbl)
            if fl & 16:
                break
            recs.append({"t": "S", "move": move, "f0": f0, "f1": f1, "ls": ls})
        else:
            st = br.ub(1)
            nb = br.ub(4) + 2
            if st:
                if br.ub(1):
                    dx = br.sb(nb)
                    dy = br.sb(nb)
                else:
                    if br.ub(1):
                        dx = 0
                        dy = br.sb(nb)
                    else:
                        dx = br.sb(nb)
                        dy = 0
                recs.append({"t": "L", "dx": dx, "dy": dy})
                x += dx
                y += dy
            else:
                cdx = br.sb(nb)
                cdy = br.sb(nb)
                adx = br.sb(nb)
                ady = br.sb(nb)
                recs.append({"t": "Q", "cdx": cdx, "cdy": cdy, "adx": adx, "ady": ady})
                x += cdx + adx
                y += cdy + ady
    return {"cid": cid, "tid": tid, "ver": ver, "bounds": b0, "layers": [{"fills": fills, "lines": lines, "recs": recs}]}


def _mul_mat(m1, m2):
    a1, b1, c1, d1, x1, y1 = m1
    a2, b2, c2, d2, x2, y2 = m2
    return (a1 * a2 + c1 * b2, b1 * a2 + d1 * b2, a1 * c2 + c1 * d2, b1 * c2 + d1 * d2, a1 * x2 + c1 * y2 + x1, b1 * x2 + d1 * y2 + y1)


def _apply_mat(m, x: float, y: float) -> tuple[float, float]:
    a, b, c, d, tx, ty = m
    return (a * x + c * y + tx, b * x + d * y + ty)


def _collect_frame(buf: bytes | bytearray, defs: dict, cid: int, mat, frame: int = 0):
    if cid not in defs:
        return []
    tid, _hpos, pos, tl = defs[cid]
    if tid in (2, 22, 32, 83):
        return [(parse_shape_layers(buf, tid, pos, tl), mat)]
    if tid in (46, 84):
        return [(_parse_morph_for_render(buf, tid, pos, tl), mat)]
    if tid == 39:
        p = pos + 4
        end = pos + tl
        fr = 0
        disp: dict[int, tuple[int, Any]] = {}
        clip: dict[int, int] = {}
        while p + 2 <= end:
            tc = struct.unpack_from("<H", buf, p)[0]
            p += 2
            t = tc >> 6
            l = tc & 0x3F
            if l == 0x3F:
                l = struct.unpack_from("<I", buf, p)[0]
                p += 4
            if t == 0:
                break
            elif t == 1:
                if fr == frame:
                    break
                fr += 1
            elif t == 28:
                dep = struct.unpack_from("<H", buf, p)[0]
                disp.pop(dep, None)
                clip.pop(dep, None)
            elif t in (26, 70):
                if t == 26:
                    fl = buf[p]
                    dep = struct.unpack_from("<H", buf, p + 1)[0]
                    br = BitReader(buf, p + 3)
                else:
                    fl = buf[p]
                    f2 = buf[p + 1]
                    dep = struct.unpack_from("<H", buf, p + 2)[0]
                    br = BitReader(buf, p + 4)
                    if f2 & 0x10:
                        while br.d[br.byte] != 0:
                            br.byte += 1
                        br.byte += 1
                cc = br.u16() if (fl & 2) else disp.get(dep, (None, None))[0]
                cm = br.matrix() if (fl & 4) else disp.get(dep, (None, (1, 0, 0, 1, 0, 0)))[1]
                if fl & 8:
                    br.align()
                    ha = br.ub(1)
                    hm = br.ub(1)
                    nb = br.ub(4)
                    if hm:
                        for _ in range(4):
                            br.sb(nb)
                    if ha:
                        for _ in range(4):
                            br.sb(nb)
                    br.align()
                if fl & 16:
                    br.u16()
                if fl & 32:
                    while br.d[br.byte] != 0:
                        br.byte += 1
                    br.byte += 1
                if fl & 64:
                    clip[dep] = br.u16()
                if cc is not None:
                    disp[dep] = (cc, cm)
            p += l
        out = []
        for dep in sorted(disp):
            if dep in clip:
                continue
            cc, cm = disp[dep]
            out.extend(_collect_frame(buf, defs, cc, _mul_mat(mat, cm), 0))
        return out
    return []


def _loops_for_layer(layer: dict[str, Any]) -> tuple[dict[int, list[list[tuple[float, float]]]], list[tuple[list[tuple[float, float]], int]]]:
    x = y = 0.0
    f0 = f1 = ls = 0
    by_f: dict[int, list[list[tuple[float, float]]]] = {}
    strokes: list[tuple[list[tuple[float, float]], int]] = []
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
            pts, x, y = _flatten_edge(rec, x, y, 8)
            if f0 > 0:
                by_f.setdefault(f0, []).append(pts)
            if f1 > 0:
                by_f.setdefault(f1, []).append(list(reversed(pts)))
            if ls > 0:
                strokes.append((pts, ls))
    res: dict[int, list[list[tuple[float, float]]]] = {}
    for fid, segs in by_f.items():
        used = [False] * len(segs)

        def key(pt: tuple[float, float]) -> tuple[int, int]:
            return (round(pt[0] * 10), round(pt[1] * 10))

        sm: dict[tuple[int, int], list[int]] = {}
        for i, s in enumerate(segs):
            sm.setdefault(key(s[0]), []).append(i)
        lps = []
        for i in range(len(segs)):
            if used[i]:
                continue
            used[i] = True
            lp = list(segs[i])
            for _ in range(len(segs) + 10):
                if key(lp[-1]) == key(lp[0]) and len(lp) > 2:
                    break
                cands = [j for j in sm.get(key(lp[-1]), []) if not used[j]]
                if not cands:
                    break
                j = cands[0]
                used[j] = True
                lp.extend(segs[j][1:])
            lps.append(lp)
        res[fid] = lps
    return res, strokes


def render_sprite(
    buf: bytes | bytearray,
    defs: dict,
    cid: int,
    frame: int = 0,
    size: int = 256,
    bg: tuple[int, int, int, int] | Image.Image = (34, 37, 43, 255),
    fixed_box: tuple[float, float, float, float] | None = None,
) -> Image.Image:
    items = _collect_frame(buf, defs, cid, (1, 0, 0, 1, 0, 0), frame)
    if fixed_box is not None:
        minx, maxx, miny, maxy = fixed_box
    else:
        xs, ys = [], []
        for sh, m in items:
            b = sh["bounds"]
            for bx in (b[0] / 20.0, b[1] / 20.0):
                for by in (b[2] / 20.0, b[3] / 20.0):
                    tx, ty = _apply_mat(m, bx, by)
                    xs.append(tx)
                    ys.append(ty)
        if not xs:
            return bg.resize((size, size)) if isinstance(bg, Image.Image) else Image.new("RGBA", (size, size), bg)
        minx, maxx, miny, maxy = min(xs), max(xs), min(ys), max(ys)
    w = max(1.0, maxx - minx)
    h = max(1.0, maxy - miny)
    S = size * 2
    sc = (S * 0.78) / max(w, h)
    ox = S / 2 - (minx + maxx) / 2 * sc
    oy = S / 2 - (miny + maxy) / 2 * sc
    if isinstance(bg, Image.Image):
        canvas = bg.convert("RGBA").resize((S, S), Image.LANCZOS)
    else:
        canvas = Image.new("RGBA", (S, S), bg)
    for sh, m in items:
        for ly in sh["layers"]:
            lps_by_f, strokes = _loops_for_layer(ly)
            # Draw strokes BEFORE or AFTER fills? In SWF, strokes render on top of fills within the same layer!
            for fid, lps in sorted(lps_by_f.items()):
                if not (1 <= fid <= len(ly["fills"])):
                    continue
                st = ly["fills"][fid - 1]
                if st["kind"] == "solid":
                    col = st["rgba"]
                elif st["kind"] == "grad" and st["stops"]:
                    col = st["stops"][len(st["stops"]) // 2][1]
                else:
                    continue
                if col[3] == 0:
                    continue
                polys = [[(_apply_mat(m, px, py)[0] * sc + ox, _apply_mat(m, px, py)[1] * sc + oy) for px, py in lp] for lp in lps if len(lp) >= 3]
                if not polys:
                    continue
                if len(polys) == 1:
                    ov = Image.new("RGBA", (S, S), (0, 0, 0, 0))
                    ImageDraw.Draw(ov).polygon(polys[0], fill=col)
                    canvas = Image.alpha_composite(canvas, ov)
                else:
                    mask = Image.new("1", (S, S), 0)
                    for poly in polys:
                        pm = Image.new("1", (S, S), 0)
                        ImageDraw.Draw(pm).polygon(poly, fill=1)
                        mask = ImageChops.logical_xor(mask, pm)
                    ov = Image.new("RGBA", (S, S), (0, 0, 0, 0))
                    ov.paste(col, mask=mask.convert("L"))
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
                        tpts = [(_apply_mat(m, px, py)[0] * sc + ox, _apply_mat(m, px, py)[1] * sc + oy) for px, py in pts]
                        width = max(1, int(round(lw * max(abs(m[0]), abs(m[3])) * sc)))
                        od.line(tpts, fill=col, width=width, joint="curve")
                canvas = Image.alpha_composite(canvas, ov)
    return canvas.resize((size, size), Image.LANCZOS)
