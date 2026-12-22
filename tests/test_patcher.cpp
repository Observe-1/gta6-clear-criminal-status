#include "../src/config.hpp"
#include "../src/sf_memfile.hpp"
#include "../src/swf_patcher.hpp"

#include <cassert>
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

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "Usage: test_patcher <stock_gfx_dir> <variants_dir>\n";
        return 2;
    }
    test_memfile();
    test_config_and_json();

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
        st.stroke_px = 2.8;
        auto stats = ccp::swf::patch_gfx_in_place(hud.data(), hud.size(), st);
        assert(stats.recognized && stats.modified && stats.edited_shapes.size() == 3);
        std::cout << "[PASS] Custom purple palette dynamic in-memory patch OK\n";
    }

    std::cout << "ALL TESTS PASSED!\n";
    return 0;
}
