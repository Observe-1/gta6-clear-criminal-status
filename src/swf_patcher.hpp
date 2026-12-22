#pragma once

#include "config.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ccp::swf {

struct PatchStats {
    bool recognized = false;
    bool modified = false;
    std::string movie_kind;
    size_t recolored_slots = 0;
    std::vector<uint16_t> edited_shapes;
    std::string error;
};

namespace detail {

inline uint16_t rd_u16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

inline uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline int ub_bits(uint32_t v) {
    int b = 0;
    while (v > 0) {
        ++b;
        v >>= 1;
    }
    return b;
}

inline int sb_bits(int32_t v) {
    if (v == 0) return 1;
    if (v > 0) return ub_bits(static_cast<uint32_t>(v)) + 1;
    return ub_bits(static_cast<uint32_t>(-v - 1)) + 1;
}

struct BitReader {
    const uint8_t* d;
    size_t len;
    size_t byte = 0;
    int bit = 0;

    BitReader(const uint8_t* data, size_t size, size_t pos = 0) : d(data), len(size), byte(pos) {}

    void align() {
        if (bit != 0) {
            ++byte;
            bit = 0;
        }
    }

    uint32_t ub(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            if (byte >= len) return v;
            v = (v << 1) | ((d[byte] >> (7 - bit)) & 1u);
            if (++bit == 8) {
                bit = 0;
                ++byte;
            }
        }
        return v;
    }

    int32_t sb(int n) {
        if (n <= 0) return 0;
        uint32_t v = ub(n);
        if (n < 32 && (v & (1u << (n - 1)))) {
            return static_cast<int32_t>(v) - static_cast<int32_t>(1u << n);
        }
        return static_cast<int32_t>(v);
    }

    uint8_t u8() {
        align();
        if (byte >= len) return 0;
        return d[byte++];
    }

    uint16_t u16() {
        align();
        if (byte + 2 > len) {
            byte = len;
            return 0;
        }
        uint16_t v = rd_u16(d + byte);
        byte += 2;
        return v;
    }

    uint32_t u32() {
        align();
        if (byte + 4 > len) {
            byte = len;
            return 0;
        }
        uint32_t v = rd_u32(d + byte);
        byte += 4;
        return v;
    }

    struct Rect {
        int32_t xmin = 0, xmax = 0, ymin = 0, ymax = 0;
    };

    Rect rect_twips() {
        align();
        int nb = static_cast<int>(ub(5));
        Rect r;
        r.xmin = sb(nb);
        r.xmax = sb(nb);
        r.ymin = sb(nb);
        r.ymax = sb(nb);
        align();
        return r;
    }

    std::vector<uint8_t> matrix_raw() {
        align();
        size_t start = byte;
        if (ub(1)) {
            int nb = static_cast<int>(ub(5));
            sb(nb);
            sb(nb);
        }
        if (ub(1)) {
            int nb = static_cast<int>(ub(5));
            sb(nb);
            sb(nb);
        }
        int nb = static_cast<int>(ub(5));
        sb(nb);
        sb(nb);
        align();
        if (byte > len) byte = len;
        return std::vector<uint8_t>(d + start, d + byte);
    }

    void skip_matrix() {
        align();
        if (ub(1)) {
            int nb = static_cast<int>(ub(5));
            sb(nb);
            sb(nb);
        }
        if (ub(1)) {
            int nb = static_cast<int>(ub(5));
            sb(nb);
            sb(nb);
        }
        int nb = static_cast<int>(ub(5));
        sb(nb);
        sb(nb);
        align();
    }

    Rgba rgba(bool has_alpha) {
        Rgba c;
        c.r = u8();
        c.g = u8();
        c.b = u8();
        c.a = has_alpha ? u8() : 255;
        return c;
    }

    std::pair<size_t, Rgba> rgb_off(bool has_alpha) {
        align();
        size_t off = byte;
        return {off, rgba(has_alpha)};
    }
};

struct BitWriter {
    std::vector<uint8_t> buf;
    uint8_t cur = 0;
    int bits = 0;

    void align() {
        if (bits != 0) {
            buf.push_back(static_cast<uint8_t>(cur << (8 - bits)));
            cur = 0;
            bits = 0;
        }
    }

    void ub(uint32_t val, int n) {
        if (n <= 0) return;
        for (int i = n - 1; i >= 0; --i) {
            cur = static_cast<uint8_t>((cur << 1) | ((val >> i) & 1u));
            if (++bits == 8) {
                buf.push_back(cur);
                cur = 0;
                bits = 0;
            }
        }
    }

    void sb(int32_t val, int n) {
        if (n <= 0) return;
        uint32_t mask = (n >= 32) ? 0xFFFFFFFFu : ((1u << n) - 1u);
        ub(static_cast<uint32_t>(val) & mask, n);
    }

    void u8(uint8_t v) {
        align();
        buf.push_back(v);
    }

    void u16(uint16_t v) {
        align();
        buf.push_back(static_cast<uint8_t>(v & 0xFFu));
        buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFFu));
    }

    void raw(const std::vector<uint8_t>& b) {
        align();
        buf.insert(buf.end(), b.begin(), b.end());
    }

    void rect_twips(const BitReader::Rect& r) {
        align();
        int nb = std::max({sb_bits(r.xmin), sb_bits(r.xmax), sb_bits(r.ymin), sb_bits(r.ymax)});
        ub(static_cast<uint32_t>(nb), 5);
        sb(r.xmin, nb);
        sb(r.xmax, nb);
        sb(r.ymin, nb);
        sb(r.ymax, nb);
        align();
    }

    void rgba(Rgba c, bool has_alpha) {
        u8(c.r);
        u8(c.g);
        u8(c.b);
        if (has_alpha) u8(c.a);
    }

    std::vector<uint8_t> finish() {
        align();
        return std::move(buf);
    }
};

struct TagInfo {
    uint16_t tid = 0;
    size_t hpos = 0;
    size_t pos = 0;
    uint32_t len = 0;
};

struct DefInfo {
    uint16_t tid = 0;
    size_t hpos = 0;
    size_t pos = 0;
    uint32_t len = 0;
};

inline bool parse_swf_tags(const uint8_t* buf, size_t size, std::vector<TagInfo>& out) {
    out.clear();
    if (size < 16) return false;
    uint32_t nb = buf[8] >> 3;
    size_t pos = 8 + ((5 + 4 * nb + 7) / 8) + 4;
    if (pos >= size) return false;
    while (pos + 2 <= size) {
        size_t hpos = pos;
        uint16_t tc = rd_u16(buf + pos);
        pos += 2;
        uint16_t tid = static_cast<uint16_t>(tc >> 6);
        uint32_t tl = tc & 0x3Fu;
        if (tl == 0x3Fu) {
            if (pos + 4 > size) return false;
            tl = rd_u32(buf + pos);
            pos += 4;
        }
        if (pos + tl > size) return false;
        out.push_back({tid, hpos, pos, tl});
        pos += tl;
        if (tid == 0) break;
    }
    return !out.empty();
}

inline void build_index(
    const uint8_t* buf,
    size_t size,
    std::unordered_map<uint16_t, DefInfo>& defs,
    std::unordered_map<uint16_t, std::string>& syms
) {
    defs.clear();
    syms.clear();
    std::vector<TagInfo> tags;
    if (!parse_swf_tags(buf, size, tags)) return;
    for (const auto& t : tags) {
        if ((t.tid == 2 || t.tid == 22 || t.tid == 32 || t.tid == 83 ||
             t.tid == 46 || t.tid == 84 || t.tid == 39) && t.len >= 2) {
            uint16_t cid = rd_u16(buf + t.pos);
            defs[cid] = {t.tid, t.hpos, t.pos, t.len};
        } else if (t.tid == 76 && t.len >= 2) {
            uint16_t cnt = rd_u16(buf + t.pos);
            size_t p = t.pos + 2;
            size_t end = t.pos + t.len;
            for (uint16_t i = 0; i < cnt && p + 2 <= end; ++i) {
                uint16_t cid = rd_u16(buf + p);
                p += 2;
                size_t s0 = p;
                while (p < end && buf[p] != 0) ++p;
                syms[cid] = std::string(reinterpret_cast<const char*>(buf + s0), p - s0);
                if (p < end) ++p;
            }
        }
    }
}

inline std::set<uint16_t> transitive_shapes(
    const uint8_t* buf,
    size_t size,
    const std::unordered_map<uint16_t, DefInfo>& defs,
    uint16_t root_cid,
    int target_frame = -1
) {
    std::set<uint16_t> out;
    std::set<std::pair<uint16_t, int>> seen;
    std::vector<std::pair<uint16_t, int>> stack;
    stack.push_back({root_cid, target_frame});
    while (!stack.empty()) {
        auto [c, tf] = stack.back();
        stack.pop_back();
        if (!seen.insert({c, tf}).second) continue;
        auto it = defs.find(c);
        if (it == defs.end()) continue;
        const DefInfo& d = it->second;
        if (d.tid == 39) {
            size_t p = d.pos + 4;
            size_t end = std::min(size, d.pos + d.len);
            int fr = 0;
            while (p + 2 <= end) {
                uint16_t tc = rd_u16(buf + p);
                p += 2;
                uint16_t t = static_cast<uint16_t>(tc >> 6);
                uint32_t l = tc & 0x3Fu;
                if (l == 0x3Fu) {
                    if (p + 4 > end) break;
                    l = rd_u32(buf + p);
                    p += 4;
                }
                if (p + l > end) break;
                if (t == 0) break;
                if (t == 1) {
                    ++fr;
                } else if (t == 26 || t == 70) {
                    if (tf < 0 || fr == tf) {
                        uint8_t fl = buf[p];
                        size_t off = p + (t == 26 ? 3 : 4);
                        if (t == 70 && p + 1 < end && (buf[p + 1] & 0x10u)) {
                            while (off < p + l && buf[off] != 0) ++off;
                            ++off;
                        }
                        if ((fl & 2u) && off + 2 <= p + l) {
                            stack.push_back({rd_u16(buf + off), -1});
                        }
                    }
                }
                p += l;
            }
        } else {
            out.insert(c);
        }
    }
    return out;
}

inline void collect_color_offsets(
    const uint8_t* buf,
    size_t size,
    uint16_t tid,
    size_t pos,
    uint32_t tl,
    std::vector<size_t>& out_offs
) {
    out_offs.clear();
    size_t end = std::min(size, pos + tl);
    BitReader br(buf, end, pos);
    br.u16();
    if (tid == 2 || tid == 22 || tid == 32 || tid == 83) {
        int ver = (tid == 2) ? 1 : (tid == 22) ? 2 : (tid == 32) ? 3 : 4;
        bool ha = ver >= 3;
        br.rect_twips();
        if (ver == 4) {
            br.rect_twips();
            br.u8();
        }
        auto rf = [&]() {
            uint32_t cnt = br.u8();
            if (cnt == 0xFF && ver >= 2) cnt = br.u16();
            for (uint32_t i = 0; i < cnt; ++i) {
                uint8_t ft = br.u8();
                if (ft == 0) {
                    out_offs.push_back(br.rgb_off(ha).first);
                } else if (ft == 0x10 || ft == 0x12 || ft == 0x13) {
                    br.skip_matrix();
                    br.align();
                    uint8_t n = br.u8() & 0x0Fu;
                    for (uint8_t s = 0; s < n; ++s) {
                        br.u8();
                        out_offs.push_back(br.rgb_off(ha).first);
                    }
                    if (ft == 0x13) br.u16();
                } else if (ft == 0x40 || ft == 0x41 || ft == 0x42 || ft == 0x43) {
                    br.u16();
                    br.skip_matrix();
                }
            }
        };
        auto rl = [&]() {
            uint32_t cnt = br.u8();
            if (cnt == 0xFF && ver >= 2) cnt = br.u16();
            for (uint32_t i = 0; i < cnt; ++i) {
                br.u16();
                if (ver == 4) {
                    uint8_t f1 = br.u8();
                    uint8_t f2 = br.u8();
                    if ((f2 & 3u) == 2u) br.u16();
                    if (f1 & 8u) {
                        uint8_t ft = br.u8();
                        if (ft == 0) {
                            out_offs.push_back(br.rgb_off(true).first);
                        } else if (ft == 0x10 || ft == 0x12 || ft == 0x13) {
                            br.skip_matrix();
                            br.align();
                            uint8_t n = br.u8() & 0x0Fu;
                            for (uint8_t s = 0; s < n; ++s) {
                                br.u8();
                                out_offs.push_back(br.rgb_off(true).first);
                            }
                            if (ft == 0x13) br.u16();
                        } else {
                            br.u16();
                            br.skip_matrix();
                        }
                    } else {
                        out_offs.push_back(br.rgb_off(true).first);
                    }
                } else {
                    out_offs.push_back(br.rgb_off(ha).first);
                }
            }
        };
        rf();
        rl();
        int nbf = static_cast<int>(br.ub(4));
        int nbl = static_cast<int>(br.ub(4));
        while (br.byte < end) {
            if (!br.ub(1)) {
                uint32_t fl = br.ub(5);
                if (fl == 0) break;
                if (fl & 1u) {
                    int mb = static_cast<int>(br.ub(5));
                    br.sb(mb);
                    br.sb(mb);
                }
                if (fl & 2u) br.ub(nbf);
                if (fl & 4u) br.ub(nbf);
                if (fl & 8u) br.ub(nbl);
                if (fl & 16u) {
                    br.align();
                    rf();
                    rl();
                    nbf = static_cast<int>(br.ub(4));
                    nbl = static_cast<int>(br.ub(4));
                }
            } else {
                uint32_t st = br.ub(1);
                int nb = static_cast<int>(br.ub(4)) + 2;
                if (st) {
                    if (br.ub(1)) {
                        br.sb(nb);
                        br.sb(nb);
                    } else {
                        br.ub(1);
                        br.sb(nb);
                    }
                } else {
                    for (int k = 0; k < 4; ++k) br.sb(nb);
                }
            }
        }
    } else if (tid == 46 || tid == 84) {
        int ver = (tid == 46) ? 1 : 2;
        br.rect_twips();
        br.rect_twips();
        if (ver == 2) {
            br.rect_twips();
            br.rect_twips();
            br.u8();
        }
        br.u32();
        uint32_t cnt = br.u8();
        if (cnt == 0xFF) cnt = br.u16();
        for (uint32_t i = 0; i < cnt; ++i) {
            uint8_t ft = br.u8();
            if (ft == 0) {
                out_offs.push_back(br.rgb_off(true).first);
                out_offs.push_back(br.rgb_off(true).first);
            } else if (ft == 0x10 || ft == 0x12 || ft == 0x13) {
                br.skip_matrix();
                br.skip_matrix();
                br.align();
                uint8_t n = br.u8();
                for (uint8_t s = 0; s < n; ++s) {
                    br.u8();
                    out_offs.push_back(br.rgb_off(true).first);
                    br.u8();
                    out_offs.push_back(br.rgb_off(true).first);
                }
                if (ft == 0x13) {
                    br.u16();
                    br.u16();
                }
            } else {
                br.u16();
                br.skip_matrix();
                br.skip_matrix();
            }
        }
        uint32_t lc = br.u8();
        if (lc == 0xFF) lc = br.u16();
        for (uint32_t i = 0; i < lc; ++i) {
            br.u16();
            br.u16();
            if (ver == 2) {
                uint8_t f1 = br.u8();
                uint8_t f2 = br.u8();
                if ((f2 & 3u) == 2u) br.u16();
                if (f1 & 8u) {
                    uint8_t ft = br.u8();
                    if (ft == 0) {
                        out_offs.push_back(br.rgb_off(true).first);
                        out_offs.push_back(br.rgb_off(true).first);
                    } else if (ft == 0x10 || ft == 0x12 || ft == 0x13) {
                        br.skip_matrix();
                        br.skip_matrix();
                        br.align();
                        uint8_t n = br.u8();
                        for (uint8_t s = 0; s < n; ++s) {
                            br.u8();
                            out_offs.push_back(br.rgb_off(true).first);
                            br.u8();
                            out_offs.push_back(br.rgb_off(true).first);
                        }
                        if (ft == 0x13) {
                            br.u16();
                            br.u16();
                        }
                    } else {
                        br.u16();
                        br.skip_matrix();
                        br.skip_matrix();
                    }
                } else {
                    out_offs.push_back(br.rgb_off(true).first);
                    out_offs.push_back(br.rgb_off(true).first);
                }
            } else {
                out_offs.push_back(br.rgb_off(true).first);
                out_offs.push_back(br.rgb_off(true).first);
            }
        }
    }
}

inline bool remap_rgb(Rgb& col, const std::vector<ColorPair>& cmap) {
    for (const auto& p : cmap) {
        if (col == p.from) {
            col = p.to;
            return true;
        }
    }
    return false;
}

inline bool remap_rgba(Rgba& col, const std::vector<ColorPair>& cmap) {
    Rgb rgb{col.r, col.g, col.b};
    if (remap_rgb(rgb, cmap)) {
        col.r = rgb.r;
        col.g = rgb.g;
        col.b = rgb.b;
        return true;
    }
    return false;
}

inline size_t recolor_shapes_inplace(
    uint8_t* buf,
    size_t size,
    const std::unordered_map<uint16_t, DefInfo>& defs,
    const std::set<uint16_t>& cids,
    const std::vector<ColorPair>& cmap
) {
    if (cmap.empty()) return 0;
    size_t changed = 0;
    std::vector<size_t> offs;
    for (uint16_t c : cids) {
        auto it = defs.find(c);
        if (it == defs.end() || it->second.tid == 39) continue;
        collect_color_offsets(buf, size, it->second.tid, it->second.pos, it->second.len, offs);
        for (size_t off : offs) {
            if (off + 3 > size) continue;
            Rgb rgb{buf[off], buf[off + 1], buf[off + 2]};
            if (remap_rgb(rgb, cmap)) {
                buf[off] = rgb.r;
                buf[off + 1] = rgb.g;
                buf[off + 2] = rgb.b;
                ++changed;
            }
        }
    }
    return changed;
}

// ---------------------------------------------------------------------------
// Multi-layer DefineShape1/2/3/4 representation for exact-length vector edits
// ---------------------------------------------------------------------------

struct FillStyle {
    enum Kind { Solid, Grad, Bmp } kind = Solid;
    Rgba rgba{};
    uint8_t ft = 0;
    uint8_t sp = 0;
    std::vector<uint8_t> mraw;
    std::vector<std::pair<uint8_t, Rgba>> stops;
    uint16_t focal = 0;
    uint16_t bid = 0;
};

struct LineStyle {
    uint16_t w = 0;
    uint8_t f1 = 0;
    uint8_t f2 = 0;
    bool has_miter = false;
    uint16_t miter = 0;
    Rgba rgba{};
};

struct ShapeRec {
    char t = 'S'; // 'S', 'L', 'Q'
    bool has_move = false;
    int32_t mx = 0, my = 0;
    int32_t f0 = -1, f1 = -1, ls = -1;
    int32_t dx = 0, dy = 0;
    int32_t cdx = 0, cdy = 0, adx = 0, ady = 0;
};

struct ShapeLayer {
    std::vector<FillStyle> fills;
    std::vector<LineStyle> lines;
    std::vector<ShapeRec> recs;
};

struct Shape {
    uint16_t cid = 0;
    uint16_t tid = 0;
    int ver = 2;
    BitReader::Rect bounds{};
    BitReader::Rect edge_bounds{};
    uint8_t shape4_flags = 0;
    std::vector<ShapeLayer> layers;
};

inline bool parse_shape_layers(const uint8_t* buf, size_t size, const DefInfo& d, Shape& sh) {
    if (d.tid != 2 && d.tid != 22 && d.tid != 32 && d.tid != 83) return false;
    sh = Shape{};
    sh.tid = d.tid;
    sh.ver = (d.tid == 2) ? 1 : (d.tid == 22) ? 2 : (d.tid == 32) ? 3 : 4;
    bool ha = sh.ver >= 3;
    size_t end = std::min(size, d.pos + d.len);
    BitReader br(buf, end, d.pos);
    sh.cid = br.u16();
    sh.bounds = br.rect_twips();
    if (sh.ver == 4) {
        sh.edge_bounds = br.rect_twips();
        sh.shape4_flags = br.u8();
    }

    auto rf = [&](std::vector<FillStyle>& fills) -> bool {
        uint32_t fc = br.u8();
        if (fc == 0xFF && sh.ver >= 2) fc = br.u16();
        fills.clear();
        for (uint32_t i = 0; i < fc; ++i) {
            FillStyle f;
            f.ft = br.u8();
            if (f.ft == 0) {
                f.kind = FillStyle::Solid;
                f.rgba = br.rgba(ha);
            } else if (f.ft == 0x10 || f.ft == 0x12 || f.ft == 0x13) {
                f.kind = FillStyle::Grad;
                f.mraw = br.matrix_raw();
                br.align();
                f.sp = br.u8();
                uint8_t n = f.sp & 0x0Fu;
                for (uint8_t s = 0; s < n; ++s) {
                    uint8_t rat = br.u8();
                    f.stops.push_back({rat, br.rgba(ha)});
                }
                if (f.ft == 0x13) f.focal = br.u16();
            } else if (f.ft == 0x40 || f.ft == 0x41 || f.ft == 0x42 || f.ft == 0x43) {
                f.kind = FillStyle::Bmp;
                f.bid = br.u16();
                f.mraw = br.matrix_raw();
            } else {
                return false;
            }
            fills.push_back(std::move(f));
        }
        return true;
    };

    auto rl = [&](std::vector<LineStyle>& lines) -> bool {
        uint32_t lc = br.u8();
        if (lc == 0xFF && sh.ver >= 2) lc = br.u16();
        lines.clear();
        for (uint32_t i = 0; i < lc; ++i) {
            LineStyle ln;
            ln.w = br.u16();
            if (sh.ver == 4) {
                ln.f1 = br.u8();
                ln.f2 = br.u8();
                if ((ln.f2 & 3u) == 2u) {
                    ln.has_miter = true;
                    ln.miter = br.u16();
                }
                if (ln.f1 & 8u) return false;
                ln.rgba = br.rgba(true);
            } else {
                ln.rgba = br.rgba(ha);
            }
            lines.push_back(ln);
        }
        return true;
    };

    ShapeLayer cur;
    if (!rf(cur.fills) || !rl(cur.lines)) return false;
    int nbf = static_cast<int>(br.ub(4));
    int nbl = static_cast<int>(br.ub(4));
    while (br.byte <= end) {
        if (!br.ub(1)) {
            uint32_t fl = br.ub(5);
            if (fl == 0) break;
            ShapeRec rec;
            rec.t = 'S';
            if (fl & 1u) {
                int mb = static_cast<int>(br.ub(5));
                rec.mx = br.sb(mb);
                rec.my = br.sb(mb);
                rec.has_move = true;
            }
            if (fl & 2u) rec.f0 = static_cast<int32_t>(br.ub(nbf));
            if (fl & 4u) rec.f1 = static_cast<int32_t>(br.ub(nbf));
            if (fl & 8u) rec.ls = static_cast<int32_t>(br.ub(nbl));
            if (fl & 16u) {
                sh.layers.push_back(std::move(cur));
                cur = ShapeLayer{};
                br.align();
                if (!rf(cur.fills) || !rl(cur.lines)) return false;
                nbf = static_cast<int>(br.ub(4));
                nbl = static_cast<int>(br.ub(4));
                continue;
            }
            cur.recs.push_back(rec);
        } else {
            uint32_t st = br.ub(1);
            int nb = static_cast<int>(br.ub(4)) + 2;
            ShapeRec rec;
            if (st) {
                rec.t = 'L';
                if (br.ub(1)) {
                    rec.dx = br.sb(nb);
                    rec.dy = br.sb(nb);
                } else {
                    if (br.ub(1)) {
                        rec.dx = 0;
                        rec.dy = br.sb(nb);
                    } else {
                        rec.dx = br.sb(nb);
                        rec.dy = 0;
                    }
                }
            } else {
                rec.t = 'Q';
                rec.cdx = br.sb(nb);
                rec.cdy = br.sb(nb);
                rec.adx = br.sb(nb);
                rec.ady = br.sb(nb);
            }
            cur.recs.push_back(rec);
        }
    }
    sh.layers.push_back(std::move(cur));
    return true;
}

inline void write_styles(BitWriter& bw, int ver, const std::vector<FillStyle>& fills, const std::vector<LineStyle>& lines) {
    bool ha = ver >= 3;
    if (fills.size() >= 0xFF && ver >= 2) {
        bw.u8(0xFF);
        bw.u16(static_cast<uint16_t>(fills.size()));
    } else {
        bw.u8(static_cast<uint8_t>(fills.size()));
    }
    for (const auto& f : fills) {
        if (f.kind == FillStyle::Solid) {
            bw.u8(0x00);
            bw.rgba(f.rgba, ha);
        } else if (f.kind == FillStyle::Grad) {
            bw.u8(f.ft);
            bw.raw(f.mraw);
            bw.u8(static_cast<uint8_t>((f.sp & 0xF0u) | f.stops.size()));
            for (const auto& [rat, col] : f.stops) {
                bw.u8(rat);
                bw.rgba(col, ha);
            }
            if (f.ft == 0x13) bw.u16(f.focal);
        } else {
            bw.u8(f.ft);
            bw.u16(f.bid);
            bw.raw(f.mraw);
        }
    }
    if (lines.size() >= 0xFF && ver >= 2) {
        bw.u8(0xFF);
        bw.u16(static_cast<uint16_t>(lines.size()));
    } else {
        bw.u8(static_cast<uint8_t>(lines.size()));
    }
    for (const auto& ln : lines) {
        bw.u16(ln.w);
        if (ver == 4) {
            bw.u8(ln.f1);
            bw.u8(ln.f2);
            if ((ln.f2 & 3u) == 2u) bw.u16(ln.miter);
            bw.rgba(ln.rgba, true);
        } else {
            bw.rgba(ln.rgba, ha);
        }
    }
}

inline std::vector<uint8_t> build_shape_bytes(
    const Shape& sh,
    const std::vector<std::vector<int>>& edge_ex,
    const std::vector<std::vector<int>>& move_ex
) {
    BitWriter bw;
    bw.u16(sh.cid);
    bw.rect_twips(sh.bounds);
    if (sh.ver == 4) {
        bw.rect_twips(sh.edge_bounds);
        bw.u8(sh.shape4_flags);
    }
    for (size_t li = 0; li < sh.layers.size(); ++li) {
        const auto& ly = sh.layers[li];
        int nbf = ub_bits(static_cast<uint32_t>(ly.fills.size()));
        int nbl = ub_bits(static_cast<uint32_t>(ly.lines.size()));
        if (li > 0) {
            bw.ub(0, 1);
            bw.ub(0x10, 5);
            bw.align();
        }
        write_styles(bw, sh.ver, ly.fills, ly.lines);
        bw.ub(static_cast<uint32_t>(nbf), 4);
        bw.ub(static_cast<uint32_t>(nbl), 4);
        for (size_t ri = 0; ri < ly.recs.size(); ++ri) {
            const auto& rec = ly.recs[ri];
            if (rec.t == 'S') {
                uint32_t fl = 0;
                if (rec.has_move) fl |= 1u;
                if (rec.f0 >= 0) fl |= 2u;
                if (rec.f1 >= 0) fl |= 4u;
                if (rec.ls >= 0) fl |= 8u;
                bw.ub(0, 1);
                bw.ub(fl, 5);
                if (fl & 1u) {
                    int ex = move_ex[li][ri];
                    int mb = std::max(sb_bits(rec.mx), sb_bits(rec.my)) + ex;
                    if (rec.mx == 0 && rec.my == 0 && ex == 0) mb = 0;
                    mb = std::min(31, mb);
                    bw.ub(static_cast<uint32_t>(mb), 5);
                    if (mb > 0) {
                        bw.sb(rec.mx, mb);
                        bw.sb(rec.my, mb);
                    }
                }
                if (fl & 2u) bw.ub(static_cast<uint32_t>(rec.f0), nbf);
                if (fl & 4u) bw.ub(static_cast<uint32_t>(rec.f1), nbf);
                if (fl & 8u) bw.ub(static_cast<uint32_t>(rec.ls), nbl);
            } else if (rec.t == 'L') {
                int ex = edge_ex[li][ri];
                int min_nb = std::max({2, sb_bits(rec.dx), sb_bits(rec.dy)});
                int nb = std::min(17, min_nb + ex);
                bw.ub(1, 1);
                bw.ub(1, 1);
                bw.ub(static_cast<uint32_t>(nb - 2), 4);
                if ((rec.dx != 0 && rec.dy != 0) || (ex > 0 && (rec.dx == 0 || rec.dy == 0))) {
                    bw.ub(1, 1);
                    bw.sb(rec.dx, nb);
                    bw.sb(rec.dy, nb);
                } else {
                    bw.ub(0, 1);
                    if (rec.dx == 0) {
                        bw.ub(1, 1);
                        bw.sb(rec.dy, nb);
                    } else {
                        bw.ub(0, 1);
                        bw.sb(rec.dx, nb);
                    }
                }
            } else {
                int ex = edge_ex[li][ri];
                int min_nb = std::max({2, sb_bits(rec.cdx), sb_bits(rec.cdy), sb_bits(rec.adx), sb_bits(rec.ady)});
                int nb = std::min(17, min_nb + ex);
                bw.ub(1, 1);
                bw.ub(0, 1);
                bw.ub(static_cast<uint32_t>(nb - 2), 4);
                bw.sb(rec.cdx, nb);
                bw.sb(rec.cdy, nb);
                bw.sb(rec.adx, nb);
                bw.sb(rec.ady, nb);
            }
        }
    }
    bw.ub(0, 6);
    return bw.finish();
}

inline size_t encoded_len(const Shape& sh) {
    std::vector<std::vector<int>> ex(sh.layers.size());
    std::vector<std::vector<int>> mx(sh.layers.size());
    for (size_t i = 0; i < sh.layers.size(); ++i) {
        ex[i].assign(sh.layers[i].recs.size(), 0);
        mx[i].assign(sh.layers[i].recs.size(), 0);
    }
    return build_shape_bytes(sh, ex, mx).size();
}

inline bool encode_shape_exact(const Shape& sh, size_t target_len, std::vector<uint8_t>& out) {
    std::vector<std::vector<int>> edge_ex(sh.layers.size());
    std::vector<std::vector<int>> move_ex(sh.layers.size());
    std::vector<std::pair<size_t, size_t>> edge_keys;
    std::vector<std::pair<size_t, size_t>> move_keys;
    for (size_t li = 0; li < sh.layers.size(); ++li) {
        size_t n = sh.layers[li].recs.size();
        edge_ex[li].assign(n, 0);
        move_ex[li].assign(n, 0);
        for (size_t ri = 0; ri < n; ++ri) {
            const auto& r = sh.layers[li].recs[ri];
            if (r.t == 'L' || r.t == 'Q') edge_keys.push_back({li, ri});
            else if (r.t == 'S' && r.has_move) move_keys.push_back({li, ri});
        }
    }
    out = build_shape_bytes(sh, edge_ex, move_ex);
    if (out.size() == target_len) return true;
    if (out.size() > target_len) return false;

    for (int pass = 0; pass < 20; ++pass) {
        for (auto [li, ri] : edge_keys) {
            if (out.size() == target_len) return true;
            const auto& r = sh.layers[li].recs[ri];
            int min_nb = (r.t == 'L')
                ? std::max({2, sb_bits(r.dx), sb_bits(r.dy)})
                : std::max({2, sb_bits(r.cdx), sb_bits(r.cdy), sb_bits(r.adx), sb_bits(r.ady)});
            if (min_nb + edge_ex[li][ri] >= 17) continue;
            ++edge_ex[li][ri];
            auto cand = build_shape_bytes(sh, edge_ex, move_ex);
            if (cand.size() <= target_len) out = std::move(cand);
            else --edge_ex[li][ri];
        }
        for (auto [li, ri] : move_keys) {
            if (out.size() == target_len) return true;
            const auto& r = sh.layers[li].recs[ri];
            int min_mb = std::max(sb_bits(r.mx), sb_bits(r.my));
            if (min_mb + move_ex[li][ri] >= 31) continue;
            ++move_ex[li][ri];
            auto cand = build_shape_bytes(sh, edge_ex, move_ex);
            if (cand.size() <= target_len) out = std::move(cand);
            else --move_ex[li][ri];
        }
        if (out.size() == target_len) return true;
    }
    return out.size() == target_len;
}

inline int32_t py_round(double x) {
    return static_cast<int32_t>(std::llrint(x));
}

inline void expand_bounds(BitReader::Rect& b, double x0_px, double x1_px, double y0_px, double y1_px) {
    b.xmin = std::min(b.xmin, py_round(x0_px * 20.0));
    b.xmax = std::max(b.xmax, py_round(x1_px * 20.0));
    b.ymin = std::min(b.ymin, py_round(y0_px * 20.0));
    b.ymax = std::max(b.ymax, py_round(y1_px * 20.0));
}

inline ShapeLayer make_diamond_layer(double cx_px, double cy_px, double r_px, Rgba fill, Rgba stroke, double stroke_px) {
    int32_t cx = py_round(cx_px * 20.0);
    int32_t cy = py_round(cy_px * 20.0);
    int32_t r  = py_round(r_px * 20.0);
    ShapeLayer ly;
    FillStyle fs;
    fs.kind = FillStyle::Solid;
    fs.rgba = fill;
    ly.fills.push_back(fs);
    int32_t ls = -1;
    if (stroke_px > 0.0) {
        LineStyle ln;
        ln.w = static_cast<uint16_t>(py_round(stroke_px * 20.0));
        ln.rgba = stroke;
        ly.lines.push_back(ln);
        ls = 1;
    }
    auto mk_l = [](int32_t dx, int32_t dy) {
        ShapeRec rec; rec.t = 'L'; rec.dx = dx; rec.dy = dy; return rec;
    };
    ShapeRec st;
    st.t = 'S'; st.has_move = true; st.mx = cx; st.my = cy - r; st.f0 = 1; st.ls = ls;
    ly.recs = {st, mk_l(r, r), mk_l(-r, r), mk_l(-r, -r), mk_l(r, -r)};
    return ly;
}

inline ShapeLayer make_check_layer(double cx_px, double cy_px, double s_px, Rgba fg, double width_px) {
    int32_t x0  = py_round((cx_px - s_px * 0.50) * 20.0);
    int32_t y0  = py_round((cy_px + s_px * 0.02) * 20.0);
    int32_t dx1 = py_round((s_px * 0.34) * 20.0);
    int32_t dy1 = py_round((s_px * 0.38) * 20.0);
    int32_t dx2 = py_round((s_px * 0.72) * 20.0);
    int32_t dy2 = py_round((-s_px * 0.80) * 20.0);
    ShapeLayer ly;
    LineStyle ln;
    ln.w = static_cast<uint16_t>(py_round(width_px * 20.0));
    ln.rgba = fg;
    ly.lines.push_back(ln);
    ShapeRec st;
    st.t = 'S'; st.has_move = true; st.mx = x0; st.my = y0; st.f0 = 0; st.f1 = 0; st.ls = 1;
    ShapeRec l1; l1.t = 'L'; l1.dx = dx1; l1.dy = dy1;
    ShapeRec l2; l2.t = 'L'; l2.dx = dx2; l2.dy = dy2;
    ly.recs = {st, l1, l2};
    return ly;
}

inline ShapeLayer make_badge_with_check_layer(
    double cx_px, double cy_px, double r_px, double s_px,
    Rgba fill, Rgba rim, double rim_px, Rgba fg, double fg_px
) {
    int32_t cx = py_round(cx_px * 20.0);
    int32_t cy = py_round(cy_px * 20.0);
    int32_t r  = py_round(r_px * 20.0);
    int32_t x0  = py_round((cx_px - s_px * 0.50) * 20.0);
    int32_t y0  = py_round((cy_px + s_px * 0.02) * 20.0);
    int32_t dx1 = py_round((s_px * 0.34) * 20.0);
    int32_t dy1 = py_round((s_px * 0.38) * 20.0);
    int32_t dx2 = py_round((s_px * 0.72) * 20.0);
    int32_t dy2 = py_round((-s_px * 0.80) * 20.0);
    ShapeLayer ly;
    FillStyle fs; fs.kind = FillStyle::Solid; fs.rgba = fill;
    ly.fills.push_back(fs);
    LineStyle l_rim; l_rim.w = static_cast<uint16_t>(py_round(rim_px * 20.0)); l_rim.rgba = rim;
    LineStyle l_fg;  l_fg.w  = static_cast<uint16_t>(py_round(fg_px * 20.0));  l_fg.rgba = fg;
    ly.lines.push_back(l_rim);
    ly.lines.push_back(l_fg);
    auto mk_l = [](int32_t dx, int32_t dy) {
        ShapeRec rec; rec.t = 'L'; rec.dx = dx; rec.dy = dy; return rec;
    };
    ShapeRec s0; s0.t = 'S'; s0.has_move = true; s0.mx = cx; s0.my = cy - r; s0.f0 = 1; s0.ls = 1;
    ShapeRec s1; s1.t = 'S'; s1.has_move = true; s1.mx = x0; s1.my = y0; s1.f0 = 0; s1.f1 = 0; s1.ls = 2;
    ly.recs = {s0, mk_l(r, r), mk_l(-r, r), mk_l(-r, -r), mk_l(r, -r), s1, mk_l(dx1, dy1), mk_l(dx2, dy2)};
    return ly;
}

inline void simplify_tiny_edges(ShapeLayer& ly, int32_t max_twips) {
    std::vector<ShapeRec> out;
    out.reserve(ly.recs.size());
    for (const auto& r : ly.recs) {
        if (r.t == 'L' && std::abs(r.dx) <= max_twips && std::abs(r.dy) <= max_twips &&
            !out.empty() && (out.back().t == 'L' || out.back().t == 'Q')) {
            if (out.back().t == 'L') {
                out.back().dx += r.dx;
                out.back().dy += r.dy;
            } else {
                out.back().adx += r.dx;
                out.back().ady += r.dy;
            }
            continue;
        }
        out.push_back(r);
    }
    ly.recs = std::move(out);
}

inline void simplify_half_arcs(ShapeLayer& ly, double max_len, double max_dist) {
    std::vector<ShapeRec> out;
    out.reserve(ly.recs.size());
    for (size_t i = 0; i < ly.recs.size();) {
        const auto& r = ly.recs[i];
        if (i + 1 < ly.recs.size() && r.t == 'Q' && ly.recs[i + 1].t == 'Q') {
            const auto& r2 = ly.recs[i + 1];
            int32_t tot_dx = r.cdx + r.adx + r2.cdx + r2.adx;
            int32_t tot_dy = r.cdy + r.ady + r2.cdy + r2.ady;
            int32_t mx = r.cdx + r.adx;
            int32_t my = r.cdy + r.ady;
            int32_t cx = py_round(2.0 * mx - 0.5 * tot_dx);
            int32_t cy = py_round(2.0 * my - 0.5 * tot_dy);
            if (std::hypot(tot_dx, tot_dy) <= max_len &&
                std::hypot(cx - 0.5 * tot_dx, cy - 0.5 * tot_dy) <= max_dist) {
                ShapeRec q;
                q.t = 'Q';
                q.cdx = cx; q.cdy = cy;
                q.adx = tot_dx - cx; q.ady = tot_dy - cy;
                out.push_back(q);
                i += 2;
                continue;
            }
        }
        out.push_back(r);
        ++i;
    }
    ly.recs = std::move(out);
}

inline std::vector<std::vector<ShapeRec>> split_subpaths(const ShapeLayer& ly) {
    std::vector<std::vector<ShapeRec>> groups;
    std::vector<ShapeRec> cur;
    for (const auto& r : ly.recs) {
        if (r.t == 'S' && r.has_move) {
            if (!cur.empty()) groups.push_back(std::move(cur));
            cur.clear();
        }
        cur.push_back(r);
    }
    if (!cur.empty()) groups.push_back(std::move(cur));
    return groups;
}

inline double subpath_area(const std::vector<ShapeRec>& sub) {
    double x = 0, y = 0;
    double minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9;
    bool any = false;
    auto upd = [&](double px, double py) {
        any = true;
        minx = std::min(minx, px); maxx = std::max(maxx, px);
        miny = std::min(miny, py); maxy = std::max(maxy, py);
    };
    for (const auto& r : sub) {
        if (r.t == 'S' && r.has_move) {
            x = r.mx / 20.0; y = r.my / 20.0; upd(x, y);
        } else if (r.t == 'L') {
            x += r.dx / 20.0; y += r.dy / 20.0; upd(x, y);
        } else if (r.t == 'Q') {
            double cx = x + r.cdx / 20.0, cy = y + r.cdy / 20.0;
            x = cx + r.adx / 20.0; y = cy + r.ady / 20.0;
            upd(cx, cy); upd(x, y);
        }
    }
    return any ? (maxx - minx) * (maxy - miny) : 0.0;
}

inline bool patch_face_circle_tag(
    uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const DefInfo& d = it->second;
    Shape sh;
    if (!parse_shape_layers(buf, size, d, sh)) return false;

    const auto& cmap = is_hard ? st.hard_map : st.prof_map;
    if (!cmap.empty()) {
        for (auto& ly : sh.layers)
            for (auto& f : ly.fills)
                if (f.kind == FillStyle::Solid) remap_rgba(f.rgba, cmap);
    }
    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if (spx > 0.0 && st.has_stroke && !sh.layers.empty() && !sh.layers[0].recs.empty()) {
        LineStyle ln;
        ln.w = static_cast<uint16_t>(py_round(spx * 20.0));
        ln.rgba = st.stroke_rgba;
        sh.layers[0].lines = {ln};
        sh.layers[0].recs[0].ls = 1;
        double pad = spx * 0.6;
        expand_bounds(sh.bounds, -25.1 - pad, 25.1 + pad, -25.1 - pad, 25.1 + pad);
    }
    if (!is_hard && st.add_pip && sh.layers.size() >= 3) {
        sh.layers[1] = make_diamond_layer(18.5, 18.5, 8.6, st.badge_bg, st.badge_rim, 1.8);
        if (st.has_crest && !sh.layers[2].fills.empty()) {
            sh.layers[2].fills[0].rgba = st.crest_rgba;
        }
        sh.layers.push_back(make_check_layer(18.5, 18.8, 6.2, st.badge_fg, 2.5));
        expand_bounds(sh.bounds, -25.0, 29.0, -25.0, 29.0);
    }
    if (is_hard && sh.layers.size() > 1 && encoded_len(sh) > d.len) {
        simplify_half_arcs(sh.layers[1], 380.0, 120.0);
    }
    if (is_hard && sh.layers.size() > 2 && encoded_len(sh) > d.len) {
        simplify_tiny_edges(sh.layers[2], 40);
    }
    if (encoded_len(sh) > d.len && sh.layers.size() >= 1) {
        simplify_tiny_edges(sh.layers[0], 30);
    }
    std::vector<uint8_t> enc;
    if (!encode_shape_exact(sh, d.len, enc)) return false;
    std::memcpy(buf + d.pos, enc.data(), d.len);
    return true;
}

inline bool patch_static_composed_tag(
    uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const DefInfo& d = it->second;
    Shape sh;
    if (!parse_shape_layers(buf, size, d, sh) || sh.ver != 2) return false;

    const auto& cmap = is_hard ? st.hard_map : st.prof_map;
    if (!cmap.empty()) {
        for (auto& ly : sh.layers)
            for (auto& f : ly.fills)
                if (f.kind == FillStyle::Solid) remap_rgba(f.rgba, cmap);
    }
    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if ((!is_hard && st.add_pip) || spx > 0.0) {
        auto subs = split_subpaths(sh.layers[0]);
        if (subs.size() > 1) {
            size_t best_idx = 0;
            double best_a = -1.0;
            for (size_t i = 0; i < subs.size(); ++i) {
                double a = subpath_area(subs[i]);
                if (a > best_a) { best_a = a; best_idx = i; }
            }
            int32_t orig_f0 = -1, orig_f1 = -1;
            for (const auto& r : subs[0]) {
                if (r.t == 'S' && r.f0 >= 0 && orig_f0 < 0) orig_f0 = r.f0;
                if (r.t == 'S' && r.f1 >= 0 && orig_f1 < 0) orig_f1 = r.f1;
            }
            auto outer = subs[best_idx];
            if (outer[0].f0 < 0 && orig_f0 >= 0) outer[0].f0 = orig_f0;
            if (outer[0].f1 < 0 && orig_f1 >= 0) outer[0].f1 = orig_f1;
            sh.layers[0].recs = std::move(outer);
        }
        if (spx > 0.0 && st.has_stroke && !sh.layers[0].fills.empty() && !sh.layers[0].recs.empty()) {
            Rgba opaque{st.stroke_rgba.r, st.stroke_rgba.g, st.stroke_rgba.b, 255};
            sh.layers[0].fills[0].rgba = opaque;
            double add_w = (spx < 3.5) ? 1.6 : 3.2;
            LineStyle ln;
            ln.w = static_cast<uint16_t>(py_round(add_w * 20.0));
            ln.rgba = opaque;
            sh.layers[0].lines = {ln};
            sh.layers[0].recs[0].ls = 1;
            double pad = add_w * 0.6;
            expand_bounds(sh.bounds, sh.bounds.xmin / 20.0 - pad, sh.bounds.xmax / 20.0 + pad,
                          sh.bounds.ymin / 20.0 - pad, sh.bounds.ymax / 20.0 + pad);
        }
    }
    if (!is_hard && st.add_pip) {
        Rgba bg{st.badge_bg.r, st.badge_bg.g, st.badge_bg.b, 255};
        Rgba rim{st.badge_rim.r, st.badge_rim.g, st.badge_rim.b, 255};
        Rgba fg{st.badge_fg.r, st.badge_fg.g, st.badge_fg.b, 255};
        sh.layers.push_back(make_diamond_layer(18.5, 18.5, 8.6, bg, rim, 1.8));
        sh.layers.push_back(make_check_layer(18.5, 18.8, 6.2, fg, 2.5));
    }
    if (is_hard && sh.layers.size() > 1 && encoded_len(sh) > d.len) {
        simplify_half_arcs(sh.layers[1], 380.0, 120.0);
    }
    if (is_hard && sh.layers.size() > 2 && encoded_len(sh) > d.len) {
        simplify_tiny_edges(sh.layers[2], 40);
    }
    if (encoded_len(sh) > d.len && sh.layers.size() >= 1) {
        simplify_tiny_edges(sh.layers[0], 30);
    }
    std::vector<uint8_t> enc;
    if (!encode_shape_exact(sh, d.len, enc)) return false;
    std::memcpy(buf + d.pos, enc.data(), d.len);
    return true;
}

inline bool patch_emoji_ring_tag(
    uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const DefInfo& d = it->second;
    Shape sh;
    if (!parse_shape_layers(buf, size, d, sh) || sh.ver != 2) return false;

    const auto& cmap = is_hard ? st.hard_map : st.prof_map;
    if (!cmap.empty()) {
        for (auto& ly : sh.layers)
            for (auto& f : ly.fills)
                if (f.kind == FillStyle::Solid) remap_rgba(f.rgba, cmap);
    }
    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if (spx > 0.0 && st.has_stroke && !sh.layers.empty() && !sh.layers[0].fills.empty() && !sh.layers[0].recs.empty()) {
        Rgba opaque{st.stroke_rgba.r, st.stroke_rgba.g, st.stroke_rgba.b, 255};
        sh.layers[0].fills[0].rgba = opaque;
        double add_w = (spx < 3.5) ? 1.6 : 3.2;
        LineStyle ln;
        ln.w = static_cast<uint16_t>(py_round(add_w * 20.0));
        ln.rgba = opaque;
        sh.layers[0].lines = {ln};
        sh.layers[0].recs[0].ls = 1;
        double pad = add_w * 0.6;
        expand_bounds(sh.bounds, sh.bounds.xmin / 20.0 - pad, sh.bounds.xmax / 20.0 + pad,
                      sh.bounds.ymin / 20.0 - pad, sh.bounds.ymax / 20.0 + pad);
    }
    if (!is_hard && st.add_pip) {
        Rgba bg{st.badge_bg.r, st.badge_bg.g, st.badge_bg.b, 255};
        Rgba rim{st.badge_rim.r, st.badge_rim.g, st.badge_rim.b, 255};
        Rgba fg{st.badge_fg.r, st.badge_fg.g, st.badge_fg.b, 255};
        sh.layers.push_back(make_badge_with_check_layer(44.5, 38.0, 8.2, 5.9, bg, rim, 1.7, fg, 2.4));
    }
    if (encoded_len(sh) > d.len && sh.layers.size() >= 2) {
        simplify_tiny_edges(sh.layers[0], 50);
        simplify_tiny_edges(sh.layers[1], 30);
    }
    if (encoded_len(sh) > d.len && sh.layers.size() >= 2) {
        simplify_half_arcs(sh.layers[0], 380.0, 120.0);
        simplify_half_arcs(sh.layers[1], 320.0, 100.0);
    }
    if (encoded_len(sh) > d.len && sh.layers.size() >= 2) {
        simplify_half_arcs(sh.layers[0], 500.0, 180.0);
        simplify_half_arcs(sh.layers[1], 500.0, 160.0);
    }
    if (is_hard && sh.layers.size() > 1 && encoded_len(sh) > d.len) {
        simplify_half_arcs(sh.layers[1], 380.0, 120.0);
    }
    if (is_hard && sh.layers.size() > 2 && encoded_len(sh) > d.len) {
        simplify_tiny_edges(sh.layers[2], 40);
    }
    std::vector<uint8_t> enc;
    if (!encode_shape_exact(sh, d.len, enc)) return false;
    std::memcpy(buf + d.pos, enc.data(), d.len);
    return true;
}

inline bool ends_with(const std::string& s, const char* suf) {
    size_t n = std::strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}

inline bool contains(const std::string& s, const char* sub) {
    return s.find(sub) != std::string::npos;
}

inline uint16_t find_sym(const std::unordered_map<uint16_t, std::string>& syms, const char* needle, bool suffix) {
    for (const auto& [cid, name] : syms) {
        if (suffix ? ends_with(name, needle) : contains(name, needle)) return cid;
    }
    return 0;
}

} // namespace detail

inline bool is_candidate_gfx_header(const uint8_t* hdr8, uint32_t& out_file_len) {
    if (hdr8[0] != 'G' || hdr8[1] != 'F' || hdr8[2] != 'X') return false;
    out_file_len = detail::rd_u32(hdr8 + 4);
    // Exact stock sizes of generic_movie.gfx, hud.gfx, map_scripted_movie.gfx in GTA VI 1.0.2.1
    return out_file_len == 314641u || out_file_len == 824949u || out_file_len == 777092u;
}

inline bool is_candidate_gfx_path(const char* path) {
    if (!path || !*path) return false;
    std::string low = to_lower_ascii(path);
    return low.find("generic_movie.gfx") != std::string::npos ||
           low.find("map_scripted_movie.gfx") != std::string::npos ||
           (low.find("hud.gfx") != std::string::npos && low.find("input_icons") == std::string::npos);
}

inline PatchStats patch_gfx_in_place(uint8_t* buf, size_t size, const ResolvedStyle& st) {
    PatchStats ps;
    if (!st.enabled || size < 32 || buf[0] != 'G' || buf[1] != 'F' || buf[2] != 'X') return ps;

    std::unordered_map<uint16_t, detail::DefInfo> defs;
    std::unordered_map<uint16_t, std::string> syms;
    detail::build_index(buf, size, defs, syms);

    uint16_t tc_cid = detail::find_sym(syms, "TemperamentComp_VIEW", true);
    uint16_t prof_blip = detail::find_sym(syms, "BlipTemperament05_VIEW", false);
    uint16_t hard_blip = detail::find_sym(syms, "BlipTemperament04_VIEW", false);

    if (tc_cid != 0) {
        // hud.gfx
        ps.recognized = true;
        ps.movie_kind = "hud.gfx";
        std::set<uint16_t> prof_tc = detail::transitive_shapes(buf, size, defs, tc_cid, 8);
        auto p12 = detail::transitive_shapes(buf, size, defs, tc_cid, 12);
        prof_tc.insert(p12.begin(), p12.end());

        std::set<uint16_t> other_tc;
        for (int fr = 0; fr < 23; ++fr) {
            if (fr == 8 || fr == 12) continue;
            auto s = detail::transitive_shapes(buf, size, defs, tc_cid, fr);
            other_tc.insert(s.begin(), s.end());
        }
        std::set<uint16_t> hard_tc;
        for (int fr : {4, 7, 11, 16}) {
            auto s = detail::transitive_shapes(buf, size, defs, tc_cid, fr);
            hard_tc.insert(s.begin(), s.end());
        }
        std::set<uint16_t> other_no_h;
        for (int fr = 0; fr < 23; ++fr) {
            if (fr == 4 || fr == 7 || fr == 11 || fr == 16) continue;
            auto s = detail::transitive_shapes(buf, size, defs, tc_cid, fr);
            other_no_h.insert(s.begin(), s.end());
        }

        uint16_t pos_cid = detail::find_sym(syms, ".BlipEmojiTemperamentPositive", true);
        uint16_t vpos_cid = detail::find_sym(syms, ".BlipEmojiTemperamentVeryPositive", true);
        uint16_t sneg_cid = detail::find_sym(syms, ".BlipEmojiTemperamentSmallNegative", true);
        auto pos_sh = pos_cid ? detail::transitive_shapes(buf, size, defs, pos_cid) : std::set<uint16_t>{};
        auto vpos_sh = vpos_cid ? detail::transitive_shapes(buf, size, defs, vpos_cid) : std::set<uint16_t>{};
        auto sneg_sh = sneg_cid ? detail::transitive_shapes(buf, size, defs, sneg_cid) : std::set<uint16_t>{};

        std::set<uint16_t> prof_all, hard_all;
        for (uint16_t c : prof_tc) if (!other_tc.count(c)) prof_all.insert(c);
        for (uint16_t c : pos_sh)  if (!sneg_sh.count(c)) prof_all.insert(c);
        for (uint16_t c : vpos_sh) if (!sneg_sh.count(c)) prof_all.insert(c);

        for (uint16_t c : hard_tc) if (!other_no_h.count(c)) hard_all.insert(c);
        for (uint16_t c : sneg_sh) if (!pos_sh.count(c) && !vpos_sh.count(c)) hard_all.insert(c);

        ps.recolored_slots += detail::recolor_shapes_inplace(buf, size, defs, prof_all, st.prof_map);
        ps.recolored_slots += detail::recolor_shapes_inplace(buf, size, defs, hard_all, st.hard_map);

        if (st.add_pip || st.stroke_px > 0.0) {
            if (detail::patch_face_circle_tag(buf, size, defs, 1750, st, false)) ps.edited_shapes.push_back(1750);
            if (detail::patch_static_composed_tag(buf, size, defs, 1813, st, false)) ps.edited_shapes.push_back(1813);
            if (detail::patch_emoji_ring_tag(buf, size, defs, 742, st, false)) ps.edited_shapes.push_back(742);
        }
        if (st.hard_stroke_px > 0.0) {
            if (detail::patch_face_circle_tag(buf, size, defs, 1723, st, true)) ps.edited_shapes.push_back(1723);
            if (detail::patch_emoji_ring_tag(buf, size, defs, 1, st, true)) ps.edited_shapes.push_back(1);
        }
        ps.modified = (ps.recolored_slots > 0 || !ps.edited_shapes.empty());
        return ps;
    }

    if (prof_blip != 0 && hard_blip != 0) {
        // generic_movie.gfx or map_scripted_movie.gfx
        ps.recognized = true;
        const bool is_gen = (defs.count(212) && defs.count(215) && size == 314641u);
        ps.movie_kind = is_gen ? "generic_movie.gfx" : "map_scripted_movie.gfx";

        auto prof_sh = detail::transitive_shapes(buf, size, defs, prof_blip);
        auto hard_sh = detail::transitive_shapes(buf, size, defs, hard_blip);
        std::set<uint16_t> prof_uniq, hard_uniq;
        for (uint16_t c : prof_sh) if (!hard_sh.count(c)) prof_uniq.insert(c);
        for (uint16_t c : hard_sh) if (!prof_sh.count(c)) hard_uniq.insert(c);

        ps.recolored_slots += detail::recolor_shapes_inplace(buf, size, defs, prof_uniq, st.prof_map);
        ps.recolored_slots += detail::recolor_shapes_inplace(buf, size, defs, hard_uniq, st.hard_map);

        uint16_t p_static = is_gen ? 212 : 642;
        uint16_t p_face   = is_gen ? 215 : 644;
        uint16_t h_static = is_gen ? 1282 : 623;
        uint16_t h_face   = is_gen ? 1284 : 626;
        // Double-check shape IDs dynamically if movie size ever differed slightly
        if (!is_gen && (!defs.count(p_static) || !defs.count(p_face))) {
            p_static = 212; p_face = 215; h_static = 1282; h_face = 1284;
        }
        if (st.add_pip || st.stroke_px > 0.0) {
            if (prof_uniq.count(p_static) && detail::patch_static_composed_tag(buf, size, defs, p_static, st, false))
                ps.edited_shapes.push_back(p_static);
            if (prof_uniq.count(p_face) && detail::patch_face_circle_tag(buf, size, defs, p_face, st, false))
                ps.edited_shapes.push_back(p_face);
        }
        if (st.hard_stroke_px > 0.0) {
            if (hard_uniq.count(h_static) && detail::patch_static_composed_tag(buf, size, defs, h_static, st, true))
                ps.edited_shapes.push_back(h_static);
            if (hard_uniq.count(h_face) && detail::patch_face_circle_tag(buf, size, defs, h_face, st, true))
                ps.edited_shapes.push_back(h_face);
        }
        ps.modified = (ps.recolored_slots > 0 || !ps.edited_shapes.empty());
        return ps;
    }

    return ps;
}

// ---------------------------------------------------------------------------
// v0.3.0 HD Vector Pipeline (uncompressed in-memory DefineShape3 upgrades)
//   - Zero destructive curve simplification
//   - Upgrades DefineShape2 (tid=22) -> DefineShape3 (tid=32) for full RGBA
//   - 16-arc silk-smooth circular pill badge + soft drop shadow + glass sheen
//   - Fine uniform rim stroke (eliminates lumpy double-thick horns)
//   - Rebuilds SWF tag stream cleanly and updates FileLength header[4..7]
// ---------------------------------------------------------------------------

namespace hd {

constexpr double kPi = 3.14159265358979323846;

inline void append_circle_contour(
    std::vector<detail::ShapeRec>& recs,
    double cx_px, double cy_px, double r_px,
    int num_arcs, int32_t f0, int32_t f1, int32_t ls
) {
    const double dth = (2.0 * kPi) / static_cast<double>(num_arcs);
    const double h = dth * 0.5;
    const double rc = r_px / std::cos(h);

    int32_t p0x = detail::py_round((cx_px + r_px) * 20.0);
    int32_t p0y = detail::py_round(cy_px * 20.0);
    int32_t cur_x = p0x;
    int32_t cur_y = p0y;

    detail::ShapeRec st;
    st.t = 'S'; st.has_move = true; st.mx = p0x; st.my = p0y;
    st.f0 = f0; st.f1 = f1; st.ls = ls;
    recs.push_back(st);

    for (int i = 0; i < num_arcs; ++i) {
        double th0 = static_cast<double>(i) * dth;
        double thm = th0 + h;
        double th1 = (i + 1 == num_arcs) ? 0.0 : (th0 + dth);

        int32_t ctrl_x = detail::py_round((cx_px + rc * std::cos(thm)) * 20.0);
        int32_t ctrl_y = detail::py_round((cy_px + rc * std::sin(thm)) * 20.0);
        int32_t end_x  = (i + 1 == num_arcs) ? p0x : detail::py_round((cx_px + r_px * std::cos(th1)) * 20.0);
        int32_t end_y  = (i + 1 == num_arcs) ? p0y : detail::py_round((cy_px + r_px * std::sin(th1)) * 20.0);

        detail::ShapeRec q;
        q.t = 'Q';
        q.cdx = ctrl_x - cur_x;
        q.cdy = ctrl_y - cur_y;
        q.adx = end_x - ctrl_x;
        q.ady = end_y - ctrl_y;
        recs.push_back(q);

        cur_x = end_x;
        cur_y = end_y;
    }
}

inline detail::ShapeLayer make_circle_layer(
    double cx_px, double cy_px, double r_px,
    Rgba fill, bool has_stroke, Rgba stroke, double stroke_px,
    int num_arcs = 16
) {
    detail::ShapeLayer ly;
    detail::FillStyle fs;
    fs.kind = detail::FillStyle::Solid;
    fs.rgba = fill;
    ly.fills.push_back(fs);
    int32_t ls = -1;
    if (has_stroke && stroke_px > 0.0) {
        detail::LineStyle ln;
        ln.w = static_cast<uint16_t>(detail::py_round(stroke_px * 20.0));
        ln.rgba = stroke;
        ly.lines.push_back(ln);
        ls = 1;
    }
    append_circle_contour(ly.recs, cx_px, cy_px, r_px, num_arcs, 1, -1, ls);
    return ly;
}

inline detail::ShapeLayer make_glass_sheen_layer(double cx_px, double cy_px, double r_px, uint8_t alpha = 46) {
    // Upper crescent arc inside the circular badge (smooth top glossy highlight)
    double ri = r_px * 0.78;
    double cy_top = cy_px - r_px * 0.04;
    int32_t x_l = detail::py_round((cx_px - ri * 0.86) * 20.0);
    int32_t y_l = detail::py_round((cy_top - ri * 0.14) * 20.0);
    int32_t x_r = detail::py_round((cx_px + ri * 0.86) * 20.0);
    int32_t y_r = y_l;
    int32_t top_cx = detail::py_round(cx_px * 20.0);
    int32_t top_cy = detail::py_round((cy_top - ri * 1.18) * 20.0);
    int32_t bot_cx = detail::py_round(cx_px * 20.0);
    int32_t bot_cy = detail::py_round((cy_top - ri * 0.56) * 20.0);

    detail::ShapeLayer ly;
    detail::FillStyle fs;
    fs.kind = detail::FillStyle::Solid;
    fs.rgba = {255, 255, 255, alpha};
    ly.fills.push_back(fs);

    detail::ShapeRec st;
    st.t = 'S'; st.has_move = true; st.mx = x_l; st.my = y_l; st.f0 = 1;
    detail::ShapeRec q1;
    q1.t = 'Q';
    q1.cdx = top_cx - x_l; q1.cdy = top_cy - y_l;
    q1.adx = x_r - top_cx; q1.ady = y_r - top_cy;
    detail::ShapeRec q2;
    q2.t = 'Q';
    q2.cdx = bot_cx - x_r; q2.cdy = bot_cy - y_r;
    q2.adx = x_l - bot_cx; q2.ady = y_l - bot_cy;
    ly.recs = {st, q1, q2};
    return ly;
}

inline detail::ShapeLayer make_check_stroke_layer(
    double cx_px, double cy_px, double r_px, Rgba col, double width_px, double off_x = 0.0, double off_y = 0.0
) {
    double s = r_px * 0.86;
    int32_t x0 = detail::py_round((cx_px + off_x - s * 0.44) * 20.0);
    int32_t y0 = detail::py_round((cy_px + off_y + s * 0.03) * 20.0);
    int32_t x1 = detail::py_round((cx_px + off_x - s * 0.11) * 20.0);
    int32_t y1 = detail::py_round((cy_px + off_y + s * 0.36) * 20.0);
    int32_t x2 = detail::py_round((cx_px + off_x + s * 0.47) * 20.0);
    int32_t y2 = detail::py_round((cy_px + off_y - s * 0.30) * 20.0);

    detail::ShapeLayer ly;
    detail::LineStyle ln;
    ln.w = static_cast<uint16_t>(detail::py_round(width_px * 20.0));
    ln.rgba = col;
    ly.lines.push_back(ln);

    detail::ShapeRec st;
    st.t = 'S'; st.has_move = true; st.mx = x0; st.my = y0; st.f0 = 0; st.f1 = 0; st.ls = 1;
    detail::ShapeRec l1; l1.t = 'L'; l1.dx = x1 - x0; l1.dy = y1 - y0;
    detail::ShapeRec l2; l2.t = 'L'; l2.dx = x2 - x1; l2.dy = y2 - y1;
    ly.recs = {st, l1, l2};
    return ly;
}

inline void append_hd_badge(detail::Shape& sh, double cx_px, double cy_px, double r_px, const ResolvedStyle& st) {
    if (st.pip_style == "diamond") {
        sh.layers.push_back(detail::make_diamond_layer(cx_px, cy_px, r_px * 0.94, st.badge_bg, st.badge_rim, 1.65));
        sh.layers.push_back(detail::make_check_layer(cx_px, cy_px + 0.3, r_px * 0.68, st.badge_fg, 2.35));
        detail::expand_bounds(sh.bounds, cx_px - r_px - 2.0, cx_px + r_px + 2.0, cy_px - r_px - 2.0, cy_px + r_px + 2.0);
        return;
    }
    // 1. Soft translucent outer drop shadow
    sh.layers.push_back(make_circle_layer(cx_px + 0.45, cy_px + 0.95, r_px + 1.15, {0, 0, 0, 102}, false, {}, 0.0, 16));
    // 2. Deep-navy pill disc + razor-clean concentric glowing accent rim
    sh.layers.push_back(make_circle_layer(cx_px, cy_px, r_px, st.badge_bg, true, st.badge_rim, 1.55, 16));
    // 3. Subtle upper inner glass sheen arc
    sh.layers.push_back(make_glass_sheen_layer(cx_px, cy_px, r_px, 46));
    // 4. Tiny dark backing shadow under checkmark + razor-crisp checkmark glyph
    sh.layers.push_back(make_check_stroke_layer(cx_px, cy_px, r_px, {0, 0, 0, 145}, 2.65, 0.25, 0.55));
    sh.layers.push_back(make_check_stroke_layer(cx_px, cy_px, r_px, st.badge_fg, 2.25, 0.0, 0.0));
    detail::expand_bounds(sh.bounds, cx_px - r_px - 2.5, cx_px + r_px + 2.8, cy_px - r_px - 2.5, cy_px + r_px + 3.0);
}

inline void upgrade_to_shape3(detail::Shape& sh) {
    if (sh.ver == 2 || sh.ver == 1) {
        sh.ver = 3;
        sh.tid = 32; // DefineShape3 (full RGBA support!)
    }
}

inline std::vector<uint8_t> encode_shape_unbounded(const detail::Shape& sh) {
    std::vector<std::vector<int>> ex(sh.layers.size());
    std::vector<std::vector<int>> mx(sh.layers.size());
    for (size_t i = 0; i < sh.layers.size(); ++i) {
        ex[i].assign(sh.layers[i].recs.size(), 0);
        mx[i].assign(sh.layers[i].recs.size(), 0);
    }
    return detail::build_shape_bytes(sh, ex, mx);
}

inline void recolor_shape_fills(detail::Shape& sh, const std::vector<ColorPair>& cmap) {
    if (cmap.empty()) return;
    for (auto& ly : sh.layers)
        for (auto& f : ly.fills)
            if (f.kind == detail::FillStyle::Solid) detail::remap_rgba(f.rgba, cmap);
}

struct TagReplacement {
    size_t hpos = 0;
    size_t end_pos = 0;
    uint16_t tid = 0;
    std::vector<uint8_t> payload;
};

inline void write_tag_header(std::vector<uint8_t>& out, uint16_t tid, uint32_t len) {
    if (len < 0x3Fu) {
        uint16_t tc = static_cast<uint16_t>((tid << 6) | len);
        out.push_back(static_cast<uint8_t>(tc & 0xFFu));
        out.push_back(static_cast<uint8_t>((tc >> 8) & 0xFFu));
    } else {
        uint16_t tc = static_cast<uint16_t>((tid << 6) | 0x3Fu);
        out.push_back(static_cast<uint8_t>(tc & 0xFFu));
        out.push_back(static_cast<uint8_t>((tc >> 8) & 0xFFu));
        out.push_back(static_cast<uint8_t>(len & 0xFFu));
        out.push_back(static_cast<uint8_t>((len >> 8) & 0xFFu));
        out.push_back(static_cast<uint8_t>((len >> 16) & 0xFFu));
        out.push_back(static_cast<uint8_t>((len >> 24) & 0xFFu));
    }
}

inline void apply_tag_replacements(std::vector<uint8_t>& buf, std::vector<TagReplacement>& reps) {
    if (reps.empty()) return;
    std::sort(reps.begin(), reps.end(), [](const TagReplacement& a, const TagReplacement& b) {
        return a.hpos < b.hpos;
    });
    std::vector<uint8_t> out;
    out.reserve(buf.size() + 2048);
    size_t cur = 0;
    for (const auto& r : reps) {
        if (r.hpos < cur || r.end_pos > buf.size()) continue;
        out.insert(out.end(), buf.begin() + static_cast<ptrdiff_t>(cur), buf.begin() + static_cast<ptrdiff_t>(r.hpos));
        write_tag_header(out, r.tid, static_cast<uint32_t>(r.payload.size()));
        out.insert(out.end(), r.payload.begin(), r.payload.end());
        cur = r.end_pos;
    }
    out.insert(out.end(), buf.begin() + static_cast<ptrdiff_t>(cur), buf.end());
    uint32_t flen = static_cast<uint32_t>(out.size());
    out[4] = static_cast<uint8_t>(flen & 0xFFu);
    out[5] = static_cast<uint8_t>((flen >> 8) & 0xFFu);
    out[6] = static_cast<uint8_t>((flen >> 16) & 0xFFu);
    out[7] = static_cast<uint8_t>((flen >> 24) & 0xFFu);
    buf.swap(out);
}

inline bool build_hd_face_circle(
    const uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, detail::DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard,
    std::vector<TagReplacement>& reps
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const auto& d = it->second;
    detail::Shape sh;
    if (!detail::parse_shape_layers(buf, size, d, sh)) return false;

    upgrade_to_shape3(sh);
    recolor_shape_fills(sh, is_hard ? st.hard_map : st.prof_map);

    // Fine crisp uniform outline on L0 (zero lumpy overhang!)
    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if (spx > 0.0 && st.has_stroke && !sh.layers.empty() && !sh.layers[0].recs.empty()) {
        detail::LineStyle ln;
        ln.w = static_cast<uint16_t>(detail::py_round(spx * 20.0));
        ln.rgba = st.stroke_rgba;
        sh.layers[0].lines = {ln};
        sh.layers[0].recs[0].ls = 1;
        double pad = spx * 0.65;
        detail::expand_bounds(sh.bounds, -25.0 - pad, 25.0 + pad, -25.0 - pad, 25.0 + pad);
    }

    // Keep L1 smooth crescent shade & enhance L2 glossy upper-left crest highlight!
    if (!is_hard && st.has_crest && sh.layers.size() >= 3 && !sh.layers[2].fills.empty()) {
        sh.layers[2].fills[0].rgba = st.crest_rgba;
    }

    // Append HD circular pill badge (or legacy diamond) as new crisp RGBA layers
    if (!is_hard && st.add_pip) {
        append_hd_badge(sh, 18.2, 17.6, 9.2, st);
    }

    auto payload = encode_shape_unbounded(sh);
    reps.push_back({d.hpos, d.pos + d.len, sh.tid, std::move(payload)});
    return true;
}

inline bool build_hd_static_composed(
    const uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, detail::DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard,
    std::vector<TagReplacement>& reps
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const auto& d = it->second;
    detail::Shape sh;
    if (!detail::parse_shape_layers(buf, size, d, sh)) return false;

    // Upgrade DefineShape2 -> DefineShape3 so soft drop shadows & glossy badge sheen work natively!
    upgrade_to_shape3(sh);
    recolor_shape_fills(sh, is_hard ? st.hard_map : st.prof_map);

    // L0 is already a dark outer halo around the head/horns — keep ALL original curves intact
    // and add only a sleek fine edge contour (zero double-thick blobbing!).
    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if (spx > 0.0 && st.has_stroke && !sh.layers.empty() && !sh.layers[0].fills.empty() && !sh.layers[0].recs.empty()) {
        Rgba rim_col{st.stroke_rgba.r, st.stroke_rgba.g, st.stroke_rgba.b, 244};
        sh.layers[0].fills[0].rgba = rim_col;
        double fine_w = std::clamp(spx * 0.58, 0.50, 1.40);
        detail::LineStyle ln;
        ln.w = static_cast<uint16_t>(detail::py_round(fine_w * 20.0));
        ln.rgba = rim_col;
        sh.layers[0].lines = {ln};
        sh.layers[0].recs[0].ls = 1;
        double pad = fine_w * 0.65;
        detail::expand_bounds(sh.bounds, sh.bounds.xmin / 20.0 - pad, sh.bounds.xmax / 20.0 + pad,
                              sh.bounds.ymin / 20.0 - pad, sh.bounds.ymax / 20.0 + pad);
    }

    if (!is_hard && st.add_pip) {
        append_hd_badge(sh, 18.0, 17.2, 9.4, st);
    }

    auto payload = encode_shape_unbounded(sh);
    reps.push_back({d.hpos, d.pos + d.len, sh.tid, std::move(payload)});
    return true;
}

inline bool build_hd_emoji_ring(
    const uint8_t* buf, size_t size,
    const std::unordered_map<uint16_t, detail::DefInfo>& defs,
    uint16_t cid, const ResolvedStyle& st, bool is_hard,
    std::vector<TagReplacement>& reps
) {
    auto it = defs.find(cid);
    if (it == defs.end()) return false;
    const auto& d = it->second;
    detail::Shape sh;
    if (!detail::parse_shape_layers(buf, size, d, sh)) return false;

    upgrade_to_shape3(sh);
    recolor_shape_fills(sh, is_hard ? st.hard_map : st.prof_map);

    double spx = is_hard ? st.hard_stroke_px : st.stroke_px;
    if (spx > 0.0 && st.has_stroke && !sh.layers.empty() && !sh.layers[0].fills.empty() && !sh.layers[0].recs.empty()) {
        Rgba rim_col{st.stroke_rgba.r, st.stroke_rgba.g, st.stroke_rgba.b, 244};
        sh.layers[0].fills[0].rgba = rim_col;
        double fine_w = std::clamp(spx * 0.58, 0.50, 1.40);
        detail::LineStyle ln;
        ln.w = static_cast<uint16_t>(detail::py_round(fine_w * 20.0));
        ln.rgba = rim_col;
        sh.layers[0].lines = {ln};
        sh.layers[0].recs[0].ls = 1;
        double pad = fine_w * 0.65;
        detail::expand_bounds(sh.bounds, sh.bounds.xmin / 20.0 - pad, sh.bounds.xmax / 20.0 + pad,
                              sh.bounds.ymin / 20.0 - pad, sh.bounds.ymax / 20.0 + pad);
    }

    if (!is_hard && st.add_pip) {
        append_hd_badge(sh, 44.0, 36.8, 9.4, st);
    }

    auto payload = encode_shape_unbounded(sh);
    reps.push_back({d.hpos, d.pos + d.len, sh.tid, std::move(payload)});
    return true;
}

} // namespace hd

inline PatchStats patch_gfx_hd(std::vector<uint8_t>& buf, const ResolvedStyle& st) {
    PatchStats ps;
    if (!st.enabled || buf.size() < 32 || buf[0] != 'G' || buf[1] != 'F' || buf[2] != 'X') return ps;

    std::unordered_map<uint16_t, detail::DefInfo> defs;
    std::unordered_map<uint16_t, std::string> syms;
    detail::build_index(buf.data(), buf.size(), defs, syms);

    uint16_t tc_cid = detail::find_sym(syms, "TemperamentComp_VIEW", true);
    uint16_t prof_blip = detail::find_sym(syms, "BlipTemperament05_VIEW", false);
    uint16_t hard_blip = detail::find_sym(syms, "BlipTemperament04_VIEW", false);

    std::vector<hd::TagReplacement> reps;

    if (tc_cid != 0) {
        ps.recognized = true;
        ps.movie_kind = "hud.gfx";
        std::set<uint16_t> prof_tc = detail::transitive_shapes(buf.data(), buf.size(), defs, tc_cid, 8);
        auto p12 = detail::transitive_shapes(buf.data(), buf.size(), defs, tc_cid, 12);
        prof_tc.insert(p12.begin(), p12.end());

        std::set<uint16_t> other_tc;
        for (int fr = 0; fr < 23; ++fr) {
            if (fr == 8 || fr == 12) continue;
            auto s = detail::transitive_shapes(buf.data(), buf.size(), defs, tc_cid, fr);
            other_tc.insert(s.begin(), s.end());
        }
        std::set<uint16_t> hard_tc;
        for (int fr : {4, 7, 11, 16}) {
            auto s = detail::transitive_shapes(buf.data(), buf.size(), defs, tc_cid, fr);
            hard_tc.insert(s.begin(), s.end());
        }
        std::set<uint16_t> other_no_h;
        for (int fr = 0; fr < 23; ++fr) {
            if (fr == 4 || fr == 7 || fr == 11 || fr == 16) continue;
            auto s = detail::transitive_shapes(buf.data(), buf.size(), defs, tc_cid, fr);
            other_no_h.insert(s.begin(), s.end());
        }

        uint16_t pos_cid = detail::find_sym(syms, ".BlipEmojiTemperamentPositive", true);
        uint16_t vpos_cid = detail::find_sym(syms, ".BlipEmojiTemperamentVeryPositive", true);
        uint16_t sneg_cid = detail::find_sym(syms, ".BlipEmojiTemperamentSmallNegative", true);
        auto pos_sh = pos_cid ? detail::transitive_shapes(buf.data(), buf.size(), defs, pos_cid) : std::set<uint16_t>{};
        auto vpos_sh = vpos_cid ? detail::transitive_shapes(buf.data(), buf.size(), defs, vpos_cid) : std::set<uint16_t>{};
        auto sneg_sh = sneg_cid ? detail::transitive_shapes(buf.data(), buf.size(), defs, sneg_cid) : std::set<uint16_t>{};

        std::set<uint16_t> prof_all, hard_all;
        for (uint16_t c : prof_tc) if (!other_tc.count(c)) prof_all.insert(c);
        for (uint16_t c : pos_sh)  if (!sneg_sh.count(c)) prof_all.insert(c);
        for (uint16_t c : vpos_sh) if (!sneg_sh.count(c)) prof_all.insert(c);
        for (uint16_t c : hard_tc) if (!other_no_h.count(c)) hard_all.insert(c);
        for (uint16_t c : sneg_sh) if (!pos_sh.count(c) && !vpos_sh.count(c)) hard_all.insert(c);

        // Recolor all unshared shapes in place first (fast, preserves untouched tags!)
        ps.recolored_slots += detail::recolor_shapes_inplace(buf.data(), buf.size(), defs, prof_all, st.prof_map);
        ps.recolored_slots += detail::recolor_shapes_inplace(buf.data(), buf.size(), defs, hard_all, st.hard_map);

        // Upgrade key unshared vector silhouettes to crisp HD DefineShape3 tags
        if (st.add_pip || st.stroke_px > 0.0 || st.has_crest) {
            if (hd::build_hd_face_circle(buf.data(), buf.size(), defs, 1750, st, false, reps)) ps.edited_shapes.push_back(1750);
            if (hd::build_hd_static_composed(buf.data(), buf.size(), defs, 1813, st, false, reps)) ps.edited_shapes.push_back(1813);
            if (hd::build_hd_emoji_ring(buf.data(), buf.size(), defs, 742, st, false, reps)) ps.edited_shapes.push_back(742);
        }
        if (st.hard_stroke_px > 0.0) {
            if (hd::build_hd_face_circle(buf.data(), buf.size(), defs, 1723, st, true, reps)) ps.edited_shapes.push_back(1723);
            if (hd::build_hd_emoji_ring(buf.data(), buf.size(), defs, 1, st, true, reps)) ps.edited_shapes.push_back(1);
        }
        hd::apply_tag_replacements(buf, reps);
        ps.modified = (ps.recolored_slots > 0 || !ps.edited_shapes.empty());
        return ps;
    }

    if (prof_blip != 0 && hard_blip != 0) {
        ps.recognized = true;
        const bool is_gen = (defs.count(212) && defs.count(215) && buf.size() == 314641u);
        ps.movie_kind = is_gen ? "generic_movie.gfx" : "map_scripted_movie.gfx";

        auto prof_sh = detail::transitive_shapes(buf.data(), buf.size(), defs, prof_blip);
        auto hard_sh = detail::transitive_shapes(buf.data(), buf.size(), defs, hard_blip);
        std::set<uint16_t> prof_uniq, hard_uniq;
        for (uint16_t c : prof_sh) if (!hard_sh.count(c)) prof_uniq.insert(c);
        for (uint16_t c : hard_sh) if (!prof_sh.count(c)) hard_uniq.insert(c);

        ps.recolored_slots += detail::recolor_shapes_inplace(buf.data(), buf.size(), defs, prof_uniq, st.prof_map);
        ps.recolored_slots += detail::recolor_shapes_inplace(buf.data(), buf.size(), defs, hard_uniq, st.hard_map);

        uint16_t p_static = is_gen ? 212 : 642;
        uint16_t p_face   = is_gen ? 215 : 644;
        uint16_t h_static = is_gen ? 1282 : 623;
        uint16_t h_face   = is_gen ? 1284 : 626;
        if (!is_gen && (!defs.count(p_static) || !defs.count(p_face))) {
            p_static = 212; p_face = 215; h_static = 1282; h_face = 1284;
        }
        if (st.add_pip || st.stroke_px > 0.0 || st.has_crest) {
            if (prof_uniq.count(p_static) && hd::build_hd_static_composed(buf.data(), buf.size(), defs, p_static, st, false, reps))
                ps.edited_shapes.push_back(p_static);
            if (prof_uniq.count(p_face) && hd::build_hd_face_circle(buf.data(), buf.size(), defs, p_face, st, false, reps))
                ps.edited_shapes.push_back(p_face);
        }
        if (st.hard_stroke_px > 0.0) {
            if (hard_uniq.count(h_static) && hd::build_hd_static_composed(buf.data(), buf.size(), defs, h_static, st, true, reps))
                ps.edited_shapes.push_back(h_static);
            if (hard_uniq.count(h_face) && hd::build_hd_face_circle(buf.data(), buf.size(), defs, h_face, st, true, reps))
                ps.edited_shapes.push_back(h_face);
        }
        hd::apply_tag_replacements(buf, reps);
        ps.modified = (ps.recolored_slots > 0 || !ps.edited_shapes.empty());
        return ps;
    }

    return ps;
}

} // namespace ccp::swf
