#include "../src/config.hpp"
#include "../src/reason_tracker.hpp"
#include "../src/sf_memfile.hpp"
#include "../src/swf_patcher.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

static std::vector<uint8_t> read_file(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary | std::ios::ate);
    if (!ifs) {
        std::cerr << "FAIL: cannot open " << p << "\n";
        std::exit(1);
    }
    auto sz = static_cast<size_t>(ifs.tellg());
    ifs.seekg(0);
    std::vector<uint8_t> b(sz);
    ifs.read(reinterpret_cast<char*>(b.data()), static_cast<std::streamsize>(sz));
    return b;
}

static void test_memfile() {
    std::vector<uint8_t> sample = {'G', 'F', 'X', '*', 1, 2, 3, 4, 5, 6};
    auto* mf = new ccp::sf::PatchedMemoryFile(sample, "hud.gfx");
    assert(mf->vtbl->is_valid(mf));
    assert(!mf->vtbl->is_writable(mf));
    assert(std::string(mf->vtbl->get_file_path(mf)) == "hud.gfx");
    assert(mf->vtbl->get_length(mf) == 10);
    assert(mf->vtbl->lget_length(mf) == 10);
    assert(mf->vtbl->tell(mf) == 0);
    assert(mf->vtbl->bytes_available(mf) == 10);

    uint8_t out[4]{};
    assert(mf->vtbl->read(mf, out, 4) == 4);
    assert(out[0] == 'G' && out[3] == '*');
    assert(mf->vtbl->tell(mf) == 4);
    assert(mf->vtbl->skip_bytes(mf, 2) == 2);
    assert(mf->vtbl->tell(mf) == 6);
    assert(mf->vtbl->seek(mf, 2, 2) == 8); // Scaleform Seek_End: len - off
    assert(mf->vtbl->seek_to_begin(mf) == 0);
    assert(mf->vtbl->read(mf, out, 4) == 4);
    assert(mf->vtbl->lseek(mf, 100, 0) == 10);
    assert(mf->vtbl->read(mf, out, 4) == 0);
    assert(!mf->vtbl->close(mf));
    assert(!mf->vtbl->is_valid(mf));

    mf->add_ref();
    assert(mf->refs.load() == 2);
    mf->release();
    assert(mf->refs.load() == 1);
    mf->release(); // deletes mf cleanly
    std::cout << "[PASS] PatchedMemoryFile ABI & refcount tests\n";
}

static void test_config_and_json() {
    std::string tmp_json = R"({
      // comment allowed
      "enabled": true,
      "preset": "custom",
      "professional_colors": {
        "face_hex": "#11AAFF",
        "highlight_hex": "#BBDDFF",
        "mid_highlight_hex": "#77CCFF",
        "horns_hex": "#0066AA",
        "rim_hex": "#004477"
      },
      "hardened_colors": {
        "face_hex": "#FF5500",
        "stroke_px": 3.5
      },
      "pip": {
        "enabled": true,
        "badge_bg_hex": "#101020",
        "badge_rim_hex": "#11AAFF",
        "check_fg_hex": "#FFFFFF"
      },
      "border": {
        "enabled": true,
        "color_hex": "#080C14",
        "stroke_px": 2.5
      }
    })";
    fs::path tp = fs::temp_directory_path() / "ccp_test_settings.json";
    {
        std::ofstream ofs(tp, std::ios::binary | std::ios::trunc);
        ofs << tmp_json;
    }
    ccp::ResolvedStyle st;
    std::string msg;
    assert(ccp::load_settings(tp, st, msg));
    assert(st.enabled && st.preset_name == "custom");
    assert(st.prof_map[0].to == (ccp::Rgb{0x11, 0xAA, 0xFF}));
    assert(st.hard_stroke_px == 3.5);
    assert(st.stroke_px == 2.5);
    fs::remove(tp);

    // Default JSON parses cleanly
    ccp::json::Value def_root;
    std::string err;
    assert(ccp::json::parse(ccp::default_settings_json(), def_root, err));
    std::cout << "[PASS] JSON parser & custom settings.json tests\n";
}

static void test_reason_tracker() {
    ccp::ResolvedStyle st;
    ccp::apply_preset("color_plus_pip", st);
    st.overlay.enabled = true;
    st.overlay.fade_in_seconds = 0.2;
    st.overlay.duration_seconds = 4.0;
    st.overlay.fade_out_seconds = 1.0;
    st.overlay.opacity = 0.72;
    st.overlay.max_lines = 4;
    st.overlay.show_delta_sign = true;
    st.overlay.show_raw_hash = false;
    st.overlay.reason_labels[0x12345678u] = "Clean heist exit";

    // Fade envelope curve checks
    assert(ccp::compute_fade_alpha(1000, 0, st.overlay) == 0.0f);
    assert(std::fabs(ccp::compute_fade_alpha(1100, 1000, st.overlay) - 0.36f) < 0.02f); // mid fade-in
    assert(std::fabs(ccp::compute_fade_alpha(2000, 1000, st.overlay) - 0.72f) < 0.01f); // hold
    assert(std::fabs(ccp::compute_fade_alpha(5700, 1000, st.overlay) - 0.36f) < 0.02f); // mid fade-out
    assert(ccp::compute_fade_alpha(6300, 1000, st.overlay) == 0.0f);                    // finished

    ccp::ReasonTracker rt;
    ccp::GameplayContext ctx{};
    ctx.player_id = 0;
    ctx.temp_level = 6; // Hardened
    ctx.temp_value = 50.0f;
    ctx.has_temp_sample = true;
    bool tc = false;
    rt.update_context(1000, ctx, tc);
    assert(!tc);

    // Custom labeled hash
    std::string dbg;
    assert(rt.record_delta(2000, 0x12345678u, 2.5f, 50.0f, 52.5f, 0, st.overlay, &dbg));
    assert(dbg.find("0x12345678") != std::string::npos);

    // Context-correlated witness event
    ctx.witnesses_active = true;
    rt.update_context(3000, ctx, tc);
    assert(rt.record_delta(3200, 0xDEADBEEFu, -3.0f, 52.5f, 49.5f, 0, st.overlay));
    rt.on_ui_trigger(3250, -3, 0xDEADBEEFu, st.overlay);

    auto snap = rt.build_snapshot(4000, st);
    assert(snap.visible && snap.alpha > 0.7f);
    assert(snap.lines.size() == 2);
    assert(snap.lines[0].find("Witness reported crime") != std::string::npos);
    assert(snap.lines[1].find("Clean heist exit") != std::string::npos);

    // Stealth + tier shift to Professional (level 7)
    ctx.witnesses_active = false;
    ctx.temp_level = 7;
    ctx.temp_value = 75.0f;
    rt.mark_stealth_activity(10000);
    rt.update_context(10500, ctx, tc);
    assert(tc);
    auto snap2 = rt.build_snapshot(11000, st);
    assert(snap2.visible && snap2.has_tier_shift);
    assert(snap2.header.find("Hardened") != std::string::npos && snap2.header.find("Professional") != std::string::npos);
    assert(snap2.lines[0].find("Stealth / quiet approach") != std::string::npos);

    // Manual D-pad Right check
    rt.on_manual_check(60000);
    auto snap3 = rt.build_snapshot(60500, st);
    assert(snap3.visible && snap3.is_manual_check && snap3.lines.size() == 3);

    // Skip silent hash 0x943FC5F5
    rt.on_ui_trigger(90000, -1, 0x943FC5F5u, st.overlay);
    assert(!rt.build_snapshot(90200, st).visible);

    // Verify v0.2 JSON overlay + reason_labels parsing
    std::string ov_json = R"({
      "enabled": true,
      "preset": "emerald_green",
      "reason_overlay": {
        "enabled": true,
        "duration_seconds": 6.0,
        "opacity": 0.55,
        "max_lines": 5,
        "position": "top_right",
        "show_raw_hash": true
      },
      "reason_labels": {
        "0xABCD1234": "Custom witness spared"
      }
    })";
    fs::path tp = fs::temp_directory_path() / "ccp_test_v02.json";
    {
        std::ofstream ofs(tp, std::ios::binary | std::ios::trunc);
        ofs << ov_json;
    }
    ccp::ResolvedStyle s2;
    std::string msg;
    assert(ccp::load_settings(tp, s2, msg));
    assert(s2.overlay.duration_seconds == 6.0);
    assert(std::fabs(s2.overlay.opacity - 0.55) < 0.001);
    assert(s2.overlay.max_lines == 5);
    assert(s2.overlay.position == "top_right");
    assert(s2.overlay.show_raw_hash);
    assert(s2.overlay.reason_labels.at(0xABCD1234u) == "Custom witness spared");
    fs::remove(tp);

    std::cout << "[PASS] v0.2 ReasonTracker, fade envelope, correlation & JSON tests\n";
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: test_patcher <stock_gfx_dir> <variants_dir>\n";
        return 2;
    }
    test_memfile();
    test_config_and_json();
    test_reason_tracker();

    fs::path stock_dir(argv[1]);
    fs::path var_dir(argv[2]);

    struct StockFile { const char* stock; const char* name; uint32_t len; };
    const StockFile files[] = {
        {"gfx_50_1176f000.gfx", "generic_movie.gfx", 314641u},
        {"gfx_51_11786000.gfx", "hud.gfx", 824949u},
        {"gfx_53_117da000.gfx", "map_scripted_movie.gfx", 777092u},
    };
    struct PresetMap { const char* preset; const char* folder; };
    const PresetMap presets[] = {
        {"color_only",           "01_ColorOnly_IceBlue"},
        {"color_plus_pip",       "02_ColorPlusPip_IceBlue_Recommended"},
        {"colorblind_okabe_ito", "03_Colorblind_OkabeIto"},
        {"emerald_green",        "04_Emerald_Green_Bonus"},
    };

    for (const auto& pm : presets) {
        ccp::ResolvedStyle st;
        ccp::apply_preset(pm.preset, st);
        // Set exact legacy v0.1/v0.2 parameters to verify backwards compatibility against RPF variants
        st.pip_style = "diamond";
        if (std::string(pm.preset) == "color_only") {
            st.has_stroke = false; st.stroke_px = 0.0; st.has_crest = false;
        } else if (std::string(pm.preset) == "colorblind_okabe_ito") {
            st.stroke_rgba = {9, 13, 22, 255}; st.stroke_px = 4.2; st.hard_stroke_px = 4.2;
            st.crest_rgba = {224, 244, 255, 215}; st.badge_bg = {9, 13, 22, 255};
        } else if (std::string(pm.preset) == "emerald_green") {
            st.stroke_rgba = {6, 32, 25, 248}; st.stroke_px = 2.8;
            st.crest_rgba = {209, 250, 229, 200}; st.badge_bg = {6, 32, 25, 255};
            st.badge_rim = {52, 211, 153, 255}; st.badge_fg = {236, 253, 245, 255};
        } else {
            st.stroke_rgba = {11, 18, 32, 248}; st.stroke_px = 2.8;
            st.crest_rgba = {224, 242, 254, 200}; st.badge_bg = {11, 18, 32, 255};
            st.badge_rim = {56, 189, 248, 255}; st.badge_fg = {240, 249, 255, 255};
        }
        for (const auto& f : files) {
            auto stock = read_file(stock_dir / f.stock);
            assert(stock.size() == f.len);
            uint32_t decl = 0;
            assert(ccp::swf::is_candidate_gfx_header(stock.data(), decl) && decl == f.len);

            auto stats = ccp::swf::patch_gfx_in_place(stock.data(), stock.size(), st);
            assert(stats.recognized && stats.modified);
            assert(stats.movie_kind == f.name);

            auto ref = read_file(var_dir / pm.folder / f.name);
            assert(stock.size() == ref.size());
            if (stock != ref) {
                size_t first_diff = 0;
                while (first_diff < stock.size() && stock[first_diff] == ref[first_diff]) ++first_diff;
                std::cerr << "FAIL byte mismatch: " << pm.preset << " / " << f.name
                          << " first_diff=" << first_diff
                          << " got=" << int(stock[first_diff])
                          << " ref=" << int(ref[first_diff]) << "\n";
                return 1;
            }
            std::cout << "[PASS] EXACT BYTE MATCH: " << pm.preset << " / " << f.name
                      << " (recolored=" << stats.recolored_slots
                      << ", shapes=" << stats.edited_shapes.size() << ")\n";
        }
    }

    // Verify blip.gfx and arbitrary GFx are NOT recognized or modified
    fs::path blip = stock_dir / "blip.gfx";
    if (fs::exists(blip)) {
        auto b = read_file(blip);
        auto orig = b;
        uint32_t d = 0;
        assert(!ccp::swf::is_candidate_gfx_header(b.data(), d));
        ccp::ResolvedStyle st;
        ccp::apply_preset("color_plus_pip", st);
        auto stats = ccp::swf::patch_gfx_in_place(b.data(), b.size(), st);
        assert(!stats.recognized && !stats.modified && b == orig);
        std::cout << "[PASS] Unrelated blip.gfx left byte-for-byte untouched\n";
    }

    // Verify custom hex palette works dynamically
    {
        auto hud = read_file(stock_dir / "gfx_51_11786000.gfx");
        ccp::ResolvedStyle st;
        ccp::apply_preset("custom", st);
        st.prof_map = ccp::make_prof_map({168,85,247}, {233,213,255}, {216,180,254}, {126,34,206}, {88,28,135}); // Purple!
        st.badge_rim = {168,85,247,255};
        st.add_pip = true;
        st.stroke_px = 1.45;
        auto stats = ccp::swf::patch_gfx_in_place(hud.data(), hud.size(), st);
        assert(stats.recognized && stats.modified && stats.edited_shapes.size() == 3);
        std::cout << "[PASS] Custom purple palette dynamic in-memory patch OK\n";
    }

    // Verify v0.3.0 HD vector DefineShape3 pipeline on all 4 presets x 3 movies!
    fs::path hd_dump_dir;
    if (argc >= 4) {
        hd_dump_dir = argv[3];
        fs::create_directories(hd_dump_dir);
    }
    for (const auto& pm : presets) {
        ccp::ResolvedStyle st;
        ccp::apply_preset(pm.preset, st);
        for (const auto& f : files) {
            auto buf = read_file(stock_dir / f.stock);
            size_t orig_sz = buf.size();
            auto stats = ccp::swf::patch_gfx_hd(buf, st);
            assert(stats.recognized && stats.modified && stats.movie_kind == f.name);
            // Verify SWF FileLength header[4..7] matches buffer size exactly!
            uint32_t decl_len = ccp::swf::detail::rd_u32(buf.data() + 4);
            assert(decl_len == buf.size());
            // Verify EVERY tag parses cleanly all the way to END tag (tid=0)!
            std::vector<ccp::swf::detail::TagInfo> tags;
            assert(ccp::swf::detail::parse_swf_tags(buf.data(), buf.size(), tags));
            assert(!tags.empty() && tags.back().tid == 0);
            // Re-index and confirm every edited shape parses back as DefineShape3 (tid=32)!
            std::unordered_map<uint16_t, ccp::swf::detail::DefInfo> defs;
            std::unordered_map<uint16_t, std::string> syms;
            ccp::swf::detail::build_index(buf.data(), buf.size(), defs, syms);
            for (uint16_t cid : stats.edited_shapes) {
                assert(defs.count(cid));
                assert(defs[cid].tid == 32); // DefineShape3!
                ccp::swf::detail::Shape roundtrip;
                assert(ccp::swf::detail::parse_shape_layers(buf.data(), buf.size(), defs[cid], roundtrip));
                assert(roundtrip.ver == 3);
            }
            if (!hd_dump_dir.empty()) {
                fs::create_directories(hd_dump_dir / pm.folder);
                std::ofstream ofs(hd_dump_dir / pm.folder / f.name, std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
            }
            std::cout << "[PASS] v0.3 HD DefineShape3 OK: " << pm.preset << " / " << f.name
                      << " (" << orig_sz << " -> " << buf.size() << " B, tags=" << tags.size()
                      << ", shapes=" << stats.edited_shapes.size() << ")\n";
        }
    }

    std::cout << "ALL TESTS PASSED!\n";
    return 0;
}
