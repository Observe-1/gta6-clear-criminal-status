#pragma once

#include "json_mini.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_map>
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

struct ReasonOverlayConfig {
    bool enabled = true;
    double duration_seconds = 4.5;
    double fade_in_seconds = 0.22;
    double fade_out_seconds = 1.25;
    double opacity = 0.72;
    int max_lines = 4;
    std::string position = "bottom_right"; // bottom_right, bottom_left, top_right, top_left
    double offset_x = 38.0;
    double offset_y = 148.0;
    double font_size_px = 14.5;
    bool show_tier_header = true;
    bool show_delta_sign = true;
    bool show_age_seconds = false;
    bool show_on_manual_check = true;
    int manual_check_hold_ms = 220;
    int manual_check_vk = 0; // optional Windows VK code (0 = disabled)
    bool show_backdrop = true;
    double backdrop_opacity = 0.46;
    bool show_raw_hash = false;
    std::unordered_map<uint32_t, std::string> reason_labels;
};

struct ResolvedStyle {
    bool enabled = true;
    std::string preset_name = "color_plus_pip";
    std::vector<ColorPair> prof_map;
    std::vector<ColorPair> hard_map;
    bool add_pip = true;
    std::string pip_style = "circle"; // "circle" (v0.3 HD pill badge) or "diamond" (legacy)
    bool has_stroke = true;
    Rgba stroke_rgba = {8, 16, 30, 238};
    double stroke_px = 1.45;
    double hard_stroke_px = 0.0;
    bool has_crest = true;
    Rgba crest_rgba = {224, 242, 254, 155};
    Rgba badge_bg = {7, 17, 31, 250};
    Rgba badge_rim = {125, 211, 252, 255};
    Rgba badge_fg = {248, 250, 252, 255};
    bool debug_log = false;
    ReasonOverlayConfig overlay;

    Rgb professional_face_rgb() const {
        for (const auto& p : prof_map) {
            if (p.from.r == 255 && p.from.g == 222 && p.from.b == 152) return p.to;
        }
        return {56, 189, 248};
    }

    Rgb hardened_face_rgb() const {
        for (const auto& p : hard_map) {
            if (p.from.r == 255 && p.from.g == 194 && p.from.b == 137) return p.to;
        }
        return {249, 115, 22}; // vanilla-ish orange #F97316
    }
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

inline bool parse_hash_key(const std::string& s, uint32_t& out) {
    if (s.empty()) return false;
    char* endp = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &endp, 0);
    if (!endp || *endp != '\0') return false;
    out = static_cast<uint32_t>(v & 0xFFFFFFFFul);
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
        st.pip_style = "circle";
        st.has_stroke = true;
        st.stroke_rgba = {8, 16, 30, 195};
        st.stroke_px = 0.9;
        st.hard_stroke_px = 0.0;
        st.has_crest = true;
        st.crest_rgba = {224, 242, 254, 130};
        st.badge_bg = {7, 17, 31, 250};
        st.badge_rim = {125, 211, 252, 255};
        st.badge_fg = {248, 250, 252, 255};
    } else if (n == "colorblind_okabe_ito" || n == "colorblind" || n == "okabe_ito" || n == "3") {
        st.preset_name = "colorblind_okabe_ito";
        st.prof_map = make_prof_map({86,180,233}, {194,231,251}, {135,204,243}, {0,114,178}, {0,82,130});
        st.hard_map = make_hard_map({232,122,43}, {245,166,108}, {213,94,0}, {155,65,0});
        st.add_pip = true;
        st.pip_style = "circle";
        st.has_stroke = true;
        st.stroke_rgba = {7, 11, 20, 248};
        st.stroke_px = 2.3;
        st.hard_stroke_px = 2.3;
        st.has_crest = true;
        st.crest_rgba = {224, 244, 255, 165};
        st.badge_bg = {7, 11, 20, 252};
        st.badge_rim = {135, 204, 243, 255};
        st.badge_fg = {255, 255, 255, 255};
    } else if (n == "emerald_green" || n == "emerald" || n == "green" || n == "4") {
        st.preset_name = "emerald_green";
        st.prof_map = make_prof_map({52,211,153}, {167,243,208}, {110,231,183}, {5,150,105}, {4,120,87});
        st.hard_map.clear();
        st.add_pip = true;
        st.pip_style = "circle";
        st.has_stroke = true;
        st.stroke_rgba = {4, 24, 19, 238};
        st.stroke_px = 1.45;
        st.hard_stroke_px = 0.0;
        st.has_crest = true;
        st.crest_rgba = {209, 250, 229, 155};
        st.badge_bg = {4, 24, 19, 250};
        st.badge_rim = {110, 231, 183, 255};
        st.badge_fg = {240, 253, 250, 255};
    } else {
        st.preset_name = (n == "custom") ? "custom" : "color_plus_pip";
        st.prof_map = make_prof_map({56,189,248}, {186,230,253}, {125,211,252}, {2,132,199}, {3,105,161});
        st.hard_map.clear();
        st.add_pip = true;
        st.pip_style = "circle";
        st.has_stroke = true;
        st.stroke_rgba = {8, 16, 30, 238};
        st.stroke_px = 1.45;
        st.hard_stroke_px = 0.0;
        st.has_crest = true;
        st.crest_rgba = {224, 242, 254, 155};
        st.badge_bg = {7, 17, 31, 250};
        st.badge_rim = {125, 211, 252, 255};
        st.badge_fg = {248, 250, 252, 255};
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
    "style": "circle",
    "badge_bg_hex": "#07111F",
    "badge_rim_hex": "#7DD3FC",
    "check_fg_hex": "#F8FAFC"
  },
  "border": {
    "override_preset": false,
    "enabled": true,
    "color_hex": "#08101E",
    "stroke_px": 1.45,
    "crest_highlight_enabled": true,
    "crest_highlight_hex": "#E0F2FE",
    "crest_highlight_alpha": 155
  },
  "reason_overlay": {
    "enabled": true,
    "duration_seconds": 4.5,
    "fade_in_seconds": 0.22,
    "fade_out_seconds": 1.25,
    "opacity": 0.72,
    "max_lines": 4,
    "position": "bottom_right",
    "offset_x": 38.0,
    "offset_y": 148.0,
    "font_size_px": 14.5,
    "show_tier_header": true,
    "show_delta_sign": true,
    "show_age_seconds": false,
    "show_on_manual_check": true,
    "manual_check_hold_ms": 220,
    "manual_check_vk": 0,
    "show_backdrop": true,
    "backdrop_opacity": 0.46,
    "show_raw_hash": false
  },
  "reason_labels": {},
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
    out.overlay = ReasonOverlayConfig{};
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
            if (const auto* sv = pip->get("style"); sv && sv->is_string()) {
                std::string s = to_lower_ascii(sv->as_string());
                if (s == "circle" || s == "diamond") out.pip_style = s;
            }
            Rgb bg = read_rgb(pip, "badge_bg_hex", {out.badge_bg.r, out.badge_bg.g, out.badge_bg.b});
            Rgb rim = read_rgb(pip, "badge_rim_hex", {out.badge_rim.r, out.badge_rim.g, out.badge_rim.b});
            Rgb fg = read_rgb(pip, "check_fg_hex", {out.badge_fg.r, out.badge_fg.g, out.badge_fg.b});
            out.badge_bg = {bg.r, bg.g, bg.b, 250};
            out.badge_rim = {rim.r, rim.g, rim.b, 255};
            out.badge_fg = {fg.r, fg.g, fg.b, 255};
        }
    }

    if (const auto* br = root.get("border"); br && br->is_object()) {
        const bool ov = is_custom || (br->get("override_preset") && br->get("override_preset")->as_bool(false));
        if (ov) {
            if (const auto* v = br->get("enabled"); v && v->is_bool()) out.has_stroke = v->as_bool(true);
            Rgb col = read_rgb(br, "color_hex", {out.stroke_rgba.r, out.stroke_rgba.g, out.stroke_rgba.b});
            out.stroke_rgba = {col.r, col.g, col.b, 238};
            if (const auto* sp = br->get("stroke_px"); sp && sp->is_number()) {
                out.stroke_px = std::clamp(sp->as_number(1.45), 0.0, 6.0);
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

    if (const auto* ov = root.get("reason_overlay"); ov && ov->is_object()) {
        auto& o = out.overlay;
        if (const auto* v = ov->get("enabled"); v && v->is_bool()) o.enabled = v->as_bool(true);
        if (const auto* v = ov->get("duration_seconds"); v && v->is_number())
            o.duration_seconds = std::clamp(v->as_number(4.5), 0.5, 30.0);
        if (const auto* v = ov->get("fade_in_seconds"); v && v->is_number())
            o.fade_in_seconds = std::clamp(v->as_number(0.22), 0.0, 5.0);
        if (const auto* v = ov->get("fade_out_seconds"); v && v->is_number())
            o.fade_out_seconds = std::clamp(v->as_number(1.25), 0.1, 10.0);
        if (const auto* v = ov->get("opacity"); v && v->is_number())
            o.opacity = std::clamp(v->as_number(0.72), 0.1, 1.0);
        if (const auto* v = ov->get("max_lines"); v && v->is_number())
            o.max_lines = std::clamp(v->as_int(4), 1, 8);
        if (const auto* v = ov->get("position"); v && v->is_string()) {
            std::string p = to_lower_ascii(v->as_string());
            if (p == "bottom_right" || p == "bottom_left" || p == "top_right" || p == "top_left")
                o.position = p;
        }
        if (const auto* v = ov->get("offset_x"); v && v->is_number()) o.offset_x = std::clamp(v->as_number(38.0), 0.0, 2000.0);
        if (const auto* v = ov->get("offset_y"); v && v->is_number()) o.offset_y = std::clamp(v->as_number(148.0), 0.0, 2000.0);
        if (const auto* v = ov->get("font_size_px"); v && v->is_number())
            o.font_size_px = std::clamp(v->as_number(14.5), 10.0, 32.0);
        if (const auto* v = ov->get("show_tier_header"); v && v->is_bool()) o.show_tier_header = v->as_bool(true);
        if (const auto* v = ov->get("show_delta_sign"); v && v->is_bool()) o.show_delta_sign = v->as_bool(true);
        if (const auto* v = ov->get("show_age_seconds"); v && v->is_bool()) o.show_age_seconds = v->as_bool(false);
        if (const auto* v = ov->get("show_on_manual_check"); v && v->is_bool()) o.show_on_manual_check = v->as_bool(true);
        if (const auto* v = ov->get("manual_check_hold_ms"); v && v->is_number())
            o.manual_check_hold_ms = std::clamp(v->as_int(220), 50, 2000);
        if (const auto* v = ov->get("manual_check_vk"); v && v->is_number())
            o.manual_check_vk = std::clamp(v->as_int(0), 0, 255);
        if (const auto* v = ov->get("show_backdrop"); v && v->is_bool()) o.show_backdrop = v->as_bool(true);
        if (const auto* v = ov->get("backdrop_opacity"); v && v->is_number())
            o.backdrop_opacity = std::clamp(v->as_number(0.46), 0.0, 0.9);
        if (const auto* v = ov->get("show_raw_hash"); v && v->is_bool()) o.show_raw_hash = v->as_bool(false);
    }

    if (const auto* rl = root.get("reason_labels"); rl && rl->is_object()) {
        for (const auto& [k, val] : rl->as_object()) {
            if (!val.is_string()) continue;
            uint32_t h = 0;
            if (parse_hash_key(k, h)) {
                out.overlay.reason_labels[h] = val.as_string();
            }
        }
    }

    log_msg = "loaded settings.json: enabled=" + std::string(out.enabled ? "true" : "false") +
              " preset=" + out.preset_name +
              " pip=" + std::string(out.add_pip ? "on" : "off") +
              " overlay=" + std::string(out.overlay.enabled ? "on" : "off") +
              " pos=" + out.overlay.position;
    return true;
}

} // namespace ccp
