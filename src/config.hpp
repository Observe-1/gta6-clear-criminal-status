#pragma once

#include "json_mini.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace ccp {

struct Rgb {
    uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb& o) const { return r == o.r && g == o.g && b == o.b; }
};

struct Rgba {
    uint8_t r = 0, g = 0, b = 0, a = 255;
    bool operator==(const Rgba& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

struct ColorPair {
    Rgb from;
    Rgb to;
};

struct ResolvedStyle {
    bool enabled = true;
    std::string preset_name = "color_plus_pip";
    std::vector<ColorPair> prof_map;
    std::vector<ColorPair> hard_map;
    bool add_pip = true;
    bool has_stroke = true;
    Rgba stroke_rgba = {11, 18, 32, 248};
    double stroke_px = 2.8;
    double hard_stroke_px = 0.0;
    bool has_crest = true;
    Rgba crest_rgba = {224, 242, 254, 200};
    Rgba badge_bg = {11, 18, 32, 255};
    Rgba badge_rim = {56, 189, 248, 255};
    Rgba badge_fg = {240, 249, 255, 255};
    bool debug_log = false;
};

inline bool parse_hex_rgb(const std::string& s, Rgb& out) {
    size_t i = 0;
    if (!s.empty() && s[0] == '#') i = 1;
    if (s.size() - i != 6) return false;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return 10 + c - 'a';
        if (c >= 'A' && c <= 'F') return 10 + c - 'A';
        return -1;
    };
    int vals[6];
    for (int k = 0; k < 6; ++k) {
        vals[k] = nib(s[i + k]);
        if (vals[k] < 0) return false;
    }
    out.r = static_cast<uint8_t>((vals[0] << 4) | vals[1]);
    out.g = static_cast<uint8_t>((vals[2] << 4) | vals[3]);
    out.b = static_cast<uint8_t>((vals[4] << 4) | vals[5]);
    return true;
}

inline std::string to_lower_ascii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

// Verified vanilla GTA VI 1.0.2.1 Criminal Profile (Temperament) colors
namespace vanilla {
    constexpr Rgb kProfFace      = {255, 222, 152}; // #FFDE98
    constexpr Rgb kProfHighlight = {255, 249, 203}; // #FFF9CB
    constexpr Rgb kProfMid       = {255, 231, 179}; // #FFE7B3
    constexpr Rgb kProfHorns     = {254, 168,  95}; // #FEA85F
    constexpr Rgb kProfRim       = {212, 184, 126}; // #D4B87E

    constexpr Rgb kHardFace      = {255, 194, 137}; // #FFC289
    constexpr Rgb kHardHighlight = {255, 203, 155}; // #FFCB9B
    constexpr Rgb kHardHorns     = {227, 136,  59}; // #E3883B
    constexpr Rgb kHardRim       = {217, 165, 117}; // #D9A575
}

inline std::vector<ColorPair> make_prof_map(Rgb face, Rgb hi, Rgb mid, Rgb horns, Rgb rim) {
    return {
        {vanilla::kProfFace, face},
        {vanilla::kProfHighlight, hi},
        {vanilla::kProfMid, mid},
        {vanilla::kProfHorns, horns},
        {vanilla::kProfRim, rim},
    };
}

inline std::vector<ColorPair> make_hard_map(Rgb face, Rgb hi, Rgb horns, Rgb rim) {
    return {
        {vanilla::kHardFace, face},
        {vanilla::kHardHighlight, hi},
        {vanilla::kHardHorns, horns},
        {vanilla::kHardRim, rim},
    };
}

inline void apply_preset(const std::string& name, ResolvedStyle& st) {
    const std::string n = to_lower_ascii(name);
    if (n == "color_only" || n == "coloronly" || n == "purist" || n == "1") {
        st.preset_name = "color_only";
        st.prof_map = make_prof_map({56,189,248}, {186,230,253}, {125,211,252}, {2,132,199}, {3,105,161});
        st.hard_map.clear();
        st.add_pip = false;
        st.has_stroke = false;
        st.stroke_px = 0.0;
        st.hard_stroke_px = 0.0;
        st.has_crest = false;
        st.badge_bg = {11, 18, 32, 255};
        st.badge_rim = {56, 189, 248, 255};
        st.badge_fg = {240, 249, 255, 255};
    } else if (n == "colorblind_okabe_ito" || n == "colorblind" || n == "okabe_ito" || n == "3") {
        st.preset_name = "colorblind_okabe_ito";
        st.prof_map = make_prof_map({86,180,233}, {194,231,251}, {135,204,243}, {0,114,178}, {0,82,130});
        st.hard_map = make_hard_map({232,122,43}, {245,166,108}, {213,94,0}, {155,65,0});
        st.add_pip = true;
        st.has_stroke = true;
        st.stroke_rgba = {9, 13, 22, 255};
        st.stroke_px = 4.2;
        st.hard_stroke_px = 4.2;
        st.has_crest = true;
        st.crest_rgba = {224, 244, 255, 215};
        st.badge_bg = {9, 13, 22, 255};
        st.badge_rim = {135, 204, 243, 255};
        st.badge_fg = {255, 255, 255, 255};
    } else if (n == "emerald_green" || n == "emerald" || n == "green" || n == "4") {
        st.preset_name = "emerald_green";
        st.prof_map = make_prof_map({52,211,153}, {167,243,208}, {110,231,183}, {5,150,105}, {4,120,87});
        st.hard_map.clear();
        st.add_pip = true;
        st.has_stroke = true;
        st.stroke_rgba = {6, 32, 25, 248};
        st.stroke_px = 2.8;
        st.hard_stroke_px = 0.0;
        st.has_crest = true;
        st.crest_rgba = {209, 250, 229, 200};
        st.badge_bg = {6, 32, 25, 255};
        st.badge_rim = {52, 211, 153, 255};
        st.badge_fg = {236, 253, 245, 255};
    } else {
        // Default: color_plus_pip (Ice Blue #38BDF8 + Micro-Pip + Crisp Border)
        st.preset_name = (n == "custom") ? "custom" : "color_plus_pip";
        st.prof_map = make_prof_map({56,189,248}, {186,230,253}, {125,211,252}, {2,132,199}, {3,105,161});
        st.hard_map.clear();
        st.add_pip = true;
        st.has_stroke = true;
        st.stroke_rgba = {11, 18, 32, 248};
        st.stroke_px = 2.8;
        st.hard_stroke_px = 0.0;
        st.has_crest = true;
        st.crest_rgba = {224, 242, 254, 200};
        st.badge_bg = {11, 18, 32, 255};
        st.badge_rim = {56, 189, 248, 255};
        st.badge_fg = {240, 249, 255, 255};
    }
}

inline std::string default_settings_json() {
    return R"({
  "enabled": true,
  "preset": "color_plus_pip",
  "available_presets": [
    "color_only",
    "color_plus_pip",
    "colorblind_okabe_ito",
    "emerald_green",
    "custom"
  ],
  "professional_colors": {
    "override_preset": false,
    "face_hex": "#38BDF8",
    "highlight_hex": "#BAE6FD",
    "mid_highlight_hex": "#7DD3FC",
    "horns_hex": "#0284C7",
    "rim_hex": "#0369A1"
  },
  "hardened_colors": {
    "override_preset": false,
    "face_hex": "#E87A2B",
    "highlight_hex": "#F5A66C",
    "horns_hex": "#D55E00",
    "rim_hex": "#9B4100",
    "stroke_px": 0.0
  },
  "pip": {
    "override_preset": false,
    "enabled": true,
    "badge_bg_hex": "#0B1220",
    "badge_rim_hex": "#38BDF8",
    "check_fg_hex": "#F0F9FF"
  },
  "border": {
    "override_preset": false,
    "enabled": true,
    "color_hex": "#0B1220",
    "stroke_px": 2.8,
    "crest_highlight_enabled": true,
    "crest_highlight_hex": "#E0F2FE",
    "crest_highlight_alpha": 200
  },
  "debug_log": false
}
)";
}

inline bool write_default_settings(const std::filesystem::path& path) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    const std::string body = default_settings_json();
    ofs.write(body.data(), static_cast<std::streamsize>(body.size()));
    return static_cast<bool>(ofs);
}

inline bool load_settings(const std::filesystem::path& path, ResolvedStyle& out, std::string& log_msg) {
    apply_preset("color_plus_pip", out);
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        if (write_default_settings(path)) {
            log_msg = "settings.json not found; created default preset=color_plus_pip";
        } else {
            log_msg = "settings.json not found (could not create default); using built-in preset=color_plus_pip";
        }
        return true;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        log_msg = "failed to open settings.json; using built-in preset=color_plus_pip";
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    json::Value root;
    std::string err;
    if (!json::parse(oss.str(), root, err) || !root.is_object()) {
        log_msg = "settings.json parse error (" + err + "); using built-in preset=color_plus_pip";
        return false;
    }

    if (const auto* v = root.get("enabled"); v && v->is_bool()) out.enabled = v->as_bool(true);
    if (const auto* v = root.get("debug_log"); v && v->is_bool()) out.debug_log = v->as_bool(false);

    std::string preset = "color_plus_pip";
    if (const auto* v = root.get("preset"); v && v->is_string()) preset = v->as_string();
    apply_preset(preset, out);
    const bool is_custom = (to_lower_ascii(preset) == "custom");

    auto read_rgb = [](const json::Value* obj, const char* key, Rgb fallback) -> Rgb {
        if (!obj) return fallback;
        const auto* v = obj->get(key);
        if (!v || !v->is_string()) return fallback;
        Rgb r = fallback;
        return parse_hex_rgb(v->as_string(), r) ? r : fallback;
    };

    if (const auto* pc = root.get("professional_colors"); pc && pc->is_object()) {
        const bool ov = is_custom || (pc->get("override_preset") && pc->get("override_preset")->as_bool(false));
        if (ov) {
            out.prof_map = make_prof_map(
                read_rgb(pc, "face_hex", {56,189,248}),
                read_rgb(pc, "highlight_hex", {186,230,253}),
                read_rgb(pc, "mid_highlight_hex", {125,211,252}),
                read_rgb(pc, "horns_hex", {2,132,199}),
                read_rgb(pc, "rim_hex", {3,105,161})
            );
        }
    }

    if (const auto* hc = root.get("hardened_colors"); hc && hc->is_object()) {
        const bool ov = is_custom || (hc->get("override_preset") && hc->get("override_preset")->as_bool(false));
        if (ov) {
            out.hard_map = make_hard_map(
                read_rgb(hc, "face_hex", {232,122,43}),
                read_rgb(hc, "highlight_hex", {245,166,108}),
                read_rgb(hc, "horns_hex", {213,94,0}),
                read_rgb(hc, "rim_hex", {155,65,0})
            );
            if (const auto* sp = hc->get("stroke_px"); sp && sp->is_number()) {
                out.hard_stroke_px = std::clamp(sp->as_number(0.0), 0.0, 6.0);
            }
        }
    }

    if (const auto* pip = root.get("pip"); pip && pip->is_object()) {
        const bool ov = is_custom || (pip->get("override_preset") && pip->get("override_preset")->as_bool(false));
        if (ov) {
            if (const auto* v = pip->get("enabled"); v && v->is_bool()) out.add_pip = v->as_bool(true);
            Rgb bg = read_rgb(pip, "badge_bg_hex", {out.badge_bg.r, out.badge_bg.g, out.badge_bg.b});
            Rgb rim = read_rgb(pip, "badge_rim_hex", {out.badge_rim.r, out.badge_rim.g, out.badge_rim.b});
            Rgb fg = read_rgb(pip, "check_fg_hex", {out.badge_fg.r, out.badge_fg.g, out.badge_fg.b});
            out.badge_bg = {bg.r, bg.g, bg.b, 255};
            out.badge_rim = {rim.r, rim.g, rim.b, 255};
            out.badge_fg = {fg.r, fg.g, fg.b, 255};
        }
    }

    if (const auto* br = root.get("border"); br && br->is_object()) {
        const bool ov = is_custom || (br->get("override_preset") && br->get("override_preset")->as_bool(false));
        if (ov) {
            if (const auto* v = br->get("enabled"); v && v->is_bool()) out.has_stroke = v->as_bool(true);
            Rgb col = read_rgb(br, "color_hex", {out.stroke_rgba.r, out.stroke_rgba.g, out.stroke_rgba.b});
            out.stroke_rgba = {col.r, col.g, col.b, 248};
            if (const auto* sp = br->get("stroke_px"); sp && sp->is_number()) {
                out.stroke_px = std::clamp(sp->as_number(2.8), 0.0, 6.0);
            }
            if (!out.has_stroke) out.stroke_px = 0.0;
            if (const auto* ce = br->get("crest_highlight_enabled"); ce && ce->is_bool()) {
                out.has_crest = ce->as_bool(true);
            }
            Rgb cr = read_rgb(br, "crest_highlight_hex", {out.crest_rgba.r, out.crest_rgba.g, out.crest_rgba.b});
            int alpha = out.crest_rgba.a;
            if (const auto* ca = br->get("crest_highlight_alpha"); ca && ca->is_number()) {
                alpha = std::clamp(ca->as_int(200), 0, 255);
            }
            out.crest_rgba = {cr.r, cr.g, cr.b, static_cast<uint8_t>(alpha)};
        }
    }

    log_msg = "loaded settings.json: enabled=" + std::string(out.enabled ? "true" : "false") +
              " preset=" + out.preset_name +
              " pip=" + std::string(out.add_pip ? "on" : "off") +
              " stroke_px=" + std::to_string(out.stroke_px);
    return true;
}

} // namespace ccp
