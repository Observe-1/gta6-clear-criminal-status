#include "../include/vise.h"
#include "config.hpp"
#include "overlay.hpp"
#include "reason_tracker.hpp"
#include "sf_memfile.hpp"
#include "swf_patcher.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr const char* kPluginName    = "ClearerCriminalProfile";
constexpr const char* kPluginVersion = "0.5.0";
constexpr const char* kPluginAuthor  = "Observe-1";

// GTA VI 1.0.2.1 Xbox Series / VODKA build constants (verified by disassembly)
constexpr uint32_t kExpectedCoffTimestamp = 0x6AF783D4u;

constexpr uint64_t kRvaGfxHeaderRead = 0x01B93640ull;
constexpr uint8_t  kExpGfxHdrRead[]  = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57,
    0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B
};

constexpr uint64_t kRvaTempDeltaCore = 0x02848910ull;
constexpr uint8_t  kExpTempDeltaCore[] = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54,
    0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0x58
};

constexpr uint64_t kRvaTempUiTrigger = 0x05B679B0ull;
constexpr uint8_t  kExpTempUiTrigger[] = {
    0x56, 0x48, 0x83, 0xEC, 0x40, 0x89, 0x54, 0x24,
    0x24, 0x85, 0xD2, 0x74, 0x6D, 0x41, 0x81, 0xF8
};

constexpr uint64_t kRvaTempEvtCtor = 0x05CC9FE0ull;
constexpr uint8_t  kExpTempEvtCtor[] = {
    0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53,
    0x48, 0x83, 0xEC, 0x38, 0xC5, 0xF8, 0x29, 0x74
};

using GfxHeaderReadFn = uint8_t(__cdecl*)(void* stream, void* sf_file, void* zlib, void* heap);
using TempDeltaCoreFn = void(__cdecl*)(void* comp, uint32_t reason_hash, float delta);
using TempUiTriggerFn = void(__cdecl*)(int32_t player_id, int32_t delta_int, uint32_t reason_hash);
using TempEvtCtorFn   = void*(__cdecl*)(void* self, int32_t player_id, float delta, uint32_t reason_hash,
                                        uint32_t flags, uint32_t sub_val, uint32_t evt_type);

// Minimal XInput definition (loaded from System32 to bypass proxy xinput1_4.dll cleanly)
struct XInputGamepad {
    uint16_t buttons;
    uint8_t left_trigger;
    uint8_t right_trigger;
    int16_t thumb_lx;
    int16_t thumb_ly;
    int16_t thumb_rx;
    int16_t thumb_ry;
};
struct XInputState {
    uint32_t packet_number;
    XInputGamepad gamepad;
};
using XInputGetStateFn = uint32_t(WINAPI*)(uint32_t dwUserIndex, XInputState* pState);
constexpr uint16_t kXInputDpadRight = 0x0008u;

struct CachedNatives {
    uint64_t player_id = 0;
    uint64_t player_ped_id = 0;
    uint64_t get_wanted_level = 0;
    uint64_t get_wanted_score = 0;
    uint64_t get_temp_value = 0;
    uint64_t get_temp_level = 0;
    uint64_t get_temp_cond = 0;
    uint64_t are_witnesses_active = 0;
    uint64_t are_law_aware = 0;
    uint64_t is_ped_shooting = 0;
    uint64_t is_ped_in_melee = 0;
    uint64_t is_ped_in_any_vehicle = 0;
    uint64_t is_ped_operating_stolen = 0;
    uint64_t get_melee_target = 0;
    uint64_t was_killed_by_stealth = 0;
    uint64_t was_killed_by_takedown = 0;
};

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_hook_gfx_hdr{};
vise_handle_t g_hook_temp_delta{};
vise_handle_t g_hook_temp_ui{};
vise_handle_t g_hook_temp_evt{};
vise_handle_t g_tick_handle{};
vise_handle_t g_hud_handle{};

GfxHeaderReadFn g_orig_gfx_hdr_read = nullptr;
TempDeltaCoreFn g_orig_temp_delta_core = nullptr;
TempUiTriggerFn g_orig_temp_ui_trigger = nullptr;
TempEvtCtorFn   g_orig_temp_evt_ctor = nullptr;

std::mutex g_style_mu;
ccp::ResolvedStyle g_style;
std::filesystem::path g_settings_path;
std::filesystem::file_time_type g_settings_mtime{};
uint64_t g_last_cfg_check_ms = 0;

ccp::ReasonTracker g_tracker;
CachedNatives g_natives;
std::atomic<bool> g_natives_resolved{false};
std::atomic<int32_t> g_local_player_id{-1};

XInputGetStateFn g_xinput_get_state = nullptr;
HMODULE g_sys_xinput = nullptr;
uint64_t g_dpad_right_down_ms = 0;
bool g_dpad_right_fired = false;
bool g_vk_was_down = false;
uint64_t g_last_poll_ms = 0;

void log_msg(vise_log_level_t level, const std::string& text) {
    if (!g_host || !g_host->log) return;
    std::string full = std::string("[ClearerCriminalProfile] ") + text;
    vise_str_view_t v{full.data(), full.size()};
    g_host->log(g_host->ctx, level, v);
}

ccp::ResolvedStyle get_style_copy() {
    std::lock_guard<std::mutex> lk(g_style_mu);
    return g_style;
}

uint64_t now_ms() {
    return GetTickCount64();
}

std::filesystem::path compute_settings_path() {
    HMODULE self = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&compute_settings_path),
        &self
    );
    wchar_t path_buf[MAX_PATH * 2]{};
    DWORD n = GetModuleFileNameW(self, path_buf, static_cast<DWORD>(std::size(path_buf)));
    if (n == 0) {
        return std::filesystem::path("plugins") / "ClearerCriminalProfile" / "settings.json";
    }
    std::filesystem::path asi_path(path_buf, path_buf + n);
    return asi_path.parent_path() / "ClearerCriminalProfile" / "settings.json";
}

void maybe_reload_settings(uint64_t t) {
    if (t - g_last_cfg_check_ms < 2000ull) return;
    g_last_cfg_check_ms = t;
    std::error_code ec;
    auto mt = std::filesystem::last_write_time(g_settings_path, ec);
    if (ec || mt == g_settings_mtime) return;
    g_settings_mtime = mt;

    ccp::ResolvedStyle fresh;
    std::string msg;
    if (ccp::load_settings(g_settings_path, fresh, msg)) {
        {
            std::lock_guard<std::mutex> lk(g_style_mu);
            // Keep overlay/debug/labels live; icon colors take effect on next GFx reload
            g_style.overlay = fresh.overlay;
            g_style.debug_log = fresh.debug_log;
        }
        log_msg(VISE_LOG_INFO, "hot-reloaded overlay settings (" + msg + ")");
    }
}

uint64_t resolve_native(const char* name) {
    if (!g_host || !g_host->resolve_native_name) return 0;
    uint64_t h = 0;
    vise_str_view_t sv{name, std::strlen(name)};
    if (g_host->resolve_native_name(g_host->ctx, sv, &h) == VISE_OK) return h;
    return 0;
}

void ensure_natives_resolved() {
    if (g_natives_resolved.load(std::memory_order_relaxed)) return;
    if (!g_host || !g_host->invoke_native || !g_host->resolve_native_name) return;
    g_natives.player_id                = resolve_native("PLAYER::PLAYER_ID");
    g_natives.player_ped_id            = resolve_native("PLAYER::PLAYER_PED_ID");
    g_natives.get_wanted_level         = resolve_native("PLAYER::GET_PLAYER_WANTED_LEVEL");
    g_natives.get_wanted_score         = resolve_native("LAW::GET_WANTED_SCORE");
    g_natives.get_temp_value           = resolve_native("PLAYER::_GET_STORY_CHARACTER_TEMPERAMENT_VALUE");
    g_natives.get_temp_level           = resolve_native("PLAYER::_GET_STORY_CHARACTER_TEMPERAMENT_LEVEL");
    g_natives.get_temp_cond            = resolve_native("PLAYER::_GET_STORY_CHARACTER_TEMPERAMENT_CONDITION");
    g_natives.are_witnesses_active     = resolve_native("LAW::ARE_WITNESSES_ACTIVE");
    g_natives.are_law_aware            = resolve_native("LAW::_ARE_ANY_LAW_PEDS_AWARE_OF_PED");
    g_natives.is_ped_shooting          = resolve_native("PED::IS_PED_SHOOTING");
    g_natives.is_ped_in_melee          = resolve_native("PED::IS_PED_IN_MELEE_COMBAT");
    g_natives.is_ped_in_any_vehicle    = resolve_native("PED::IS_PED_IN_ANY_VEHICLE");
    g_natives.is_ped_operating_stolen  = resolve_native("PED::_IS_PED_OPERATING_STOLEN_VEHICLE");
    g_natives.get_melee_target         = resolve_native("PED::GET_MELEE_TARGET_FOR_PED");
    g_natives.was_killed_by_stealth    = resolve_native("PED::WAS_PED_KILLED_BY_STEALTH");
    g_natives.was_killed_by_takedown   = resolve_native("PED::WAS_PED_KILLED_BY_TAKEDOWN");
    g_natives_resolved.store(true, std::memory_order_relaxed);
}

bool call_native_0(uint64_t hash, uint64_t& ret0) {
    if (!hash || !g_host || !g_host->invoke_native) return false;
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    if (g_host->invoke_native(g_host->ctx, hash, &c) != VISE_OK || c.return_count == 0) return false;
    ret0 = c.returns[0];
    return true;
}

bool call_native_1(uint64_t hash, uint64_t arg0, uint64_t& ret0) {
    if (!hash || !g_host || !g_host->invoke_native) return false;
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    c.arg_count = 1;
    c.args[0] = arg0;
    if (g_host->invoke_native(g_host->ctx, hash, &c) != VISE_OK || c.return_count == 0) return false;
    ret0 = c.returns[0];
    return true;
}

bool call_native_2(uint64_t hash, uint64_t arg0, uint64_t arg1, uint64_t& ret0) {
    if (!hash || !g_host || !g_host->invoke_native) return false;
    vise_native_ctx_v1 c{};
    c.size = sizeof(c);
    c.arg_count = 2;
    c.args[0] = arg0;
    c.args[1] = arg1;
    if (g_host->invoke_native(g_host->ctx, hash, &c) != VISE_OK || c.return_count == 0) return false;
    ret0 = c.returns[0];
    return true;
}

// ---------------------------------------------------------------------------
// Detours (zero native calls inside detours!)
// ---------------------------------------------------------------------------

uint8_t __cdecl hook_gfx_header_read(void* stream, void* sf_file, void* zlib, void* heap) {
    if (!g_orig_gfx_hdr_read) return 0;
    const auto style = get_style_copy();
    if (!style.enabled || !sf_file) {
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    auto* hdr = static_cast<ccp::sf::SfFileHeader*>(sf_file);
    if (!hdr->vtbl || !hdr->vtbl->is_valid || !hdr->vtbl->tell || !hdr->vtbl->read || !hdr->vtbl->seek) {
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }
    if (!hdr->vtbl->is_valid(sf_file)) {
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    const char* raw_path = hdr->vtbl->get_file_path ? hdr->vtbl->get_file_path(sf_file) : nullptr;
    std::string path_str = raw_path ? raw_path : "";

    int32_t start_pos = hdr->vtbl->tell(sf_file);
    uint8_t magic8[8]{};
    if (hdr->vtbl->read(sf_file, magic8, 8) != 8) {
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    uint32_t declared_len = 0;
    bool size_match = ccp::swf::is_candidate_gfx_header(magic8, declared_len);
    bool path_match = (magic8[0] == 'G' && magic8[1] == 'F' && magic8[2] == 'X') &&
                      ccp::swf::is_candidate_gfx_path(path_str.c_str()) &&
                      declared_len >= 65536u && declared_len <= 16u * 1024u * 1024u;

    if (!size_match && !path_match) {
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    std::vector<uint8_t> buf(declared_len);
    std::memcpy(buf.data(), magic8, 8);
    uint32_t rem = declared_len - 8u;
    int32_t nread = hdr->vtbl->read(sf_file, buf.data() + 8, static_cast<int32_t>(rem));
    if (nread != static_cast<int32_t>(rem)) {
        log_msg(VISE_LOG_WARN, "short read on GFx len=" + std::to_string(declared_len) + " path='" + path_str + "'");
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    // v0.3.0 HD vector patching can cleanly grow DefineShape3 tags in memory (updates FileLength)
    ccp::swf::PatchStats stats = ccp::swf::patch_gfx_hd(buf, style);
    if (!stats.recognized || !stats.modified) {
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    std::string shapes_str;
    for (size_t i = 0; i < stats.edited_shapes.size(); ++i) {
        if (i) shapes_str += ",";
        shapes_str += "c" + std::to_string(stats.edited_shapes[i]);
    }
    log_msg(VISE_LOG_INFO,
            "patched HD " + stats.movie_kind +
            " (" + std::to_string(declared_len) + " -> " + std::to_string(buf.size()) +
            " B, preset=" + style.preset_name +
            ", pip=" + style.pip_style +
            ", recolored=" + std::to_string(stats.recolored_slots) +
            ", shapes=[" + shapes_str + "])");

    auto* mem_file = new ccp::sf::PatchedMemoryFile(std::move(buf), std::move(path_str));
    uint8_t ok = g_orig_gfx_hdr_read(stream, mem_file, zlib, heap);
    mem_file->release();
    return ok;
}

void __cdecl hook_temp_delta_core(void* comp, uint32_t reason_hash, float delta) {
    if (!g_orig_temp_delta_core) return;
    if (!comp) {
        g_orig_temp_delta_core(comp, reason_hash, delta);
        return;
    }

    const auto* base = static_cast<const uint8_t*>(comp);
    int32_t pid = *reinterpret_cast<const int32_t*>(base + 0x04);
    float old_val = *reinterpret_cast<const float*>(base + 0x144);
    int32_t cond_before = *reinterpret_cast<const int32_t*>(base + 0x148);

    g_orig_temp_delta_core(comp, reason_hash, delta);

    int32_t local_pid = g_local_player_id.load(std::memory_order_relaxed);
    if (local_pid >= 0 && pid != local_pid) return;

    float new_val = *reinterpret_cast<const float*>(base + 0x144);
    int32_t cond_after = *reinterpret_cast<const int32_t*>(base + 0x148);
    const auto style = get_style_copy();
    std::string dbg_hash;
    g_tracker.record_delta(
        now_ms(), reason_hash, delta, old_val, new_val,
        (cond_after != 0 ? cond_after : cond_before),
        style.overlay,
        style.debug_log ? &dbg_hash : nullptr
    );
    if (!dbg_hash.empty()) {
        log_msg(VISE_LOG_INFO, dbg_hash);
    }
}

void __cdecl hook_temp_ui_trigger(int32_t player_id, int32_t delta_int, uint32_t reason_hash) {
    if (!g_orig_temp_ui_trigger) return;
    g_orig_temp_ui_trigger(player_id, delta_int, reason_hash);

    int32_t local_pid = g_local_player_id.load(std::memory_order_relaxed);
    if (local_pid >= 0 && player_id != local_pid) return;

    const auto style = get_style_copy();
    g_tracker.on_ui_trigger(now_ms(), delta_int, reason_hash, style.overlay);
}

void* __cdecl hook_temp_evt_ctor(
    void* self, int32_t player_id, float delta, uint32_t reason_hash,
    uint32_t flags, uint32_t sub_val, uint32_t evt_type
) {
    if (!g_orig_temp_evt_ctor) return self;
    void* ret = g_orig_temp_evt_ctor(self, player_id, delta, reason_hash, flags, sub_val, evt_type);

    int32_t local_pid = g_local_player_id.load(std::memory_order_relaxed);
    if (local_pid < 0 || player_id == local_pid) {
        const auto style = get_style_copy();
        g_tracker.on_temp_event(now_ms(), delta, reason_hash, style.overlay);
    }
    return ret;
}

// ---------------------------------------------------------------------------
// Script tick & DX12 HUD callbacks
// ---------------------------------------------------------------------------

void __cdecl on_tick(void*, double) {
    const uint64_t t = now_ms();
    maybe_reload_settings(t);

    const auto style = get_style_copy();
    if (!style.enabled || !style.overlay.enabled) return;

    // 1. Poll manual Criminal Profile check: hold D-pad Right (XInput from System32)
    if (style.overlay.show_on_manual_check) {
        if (g_xinput_get_state) {
            bool right_held = false;
            for (uint32_t i = 0; i < 4; ++i) {
                XInputState st{};
                if (g_xinput_get_state(i, &st) == 0 && (st.gamepad.buttons & kXInputDpadRight)) {
                    right_held = true;
                    break;
                }
            }
            if (right_held) {
                if (g_dpad_right_down_ms == 0) {
                    g_dpad_right_down_ms = t;
                    g_dpad_right_fired = false;
                } else if (!g_dpad_right_fired &&
                           (t - g_dpad_right_down_ms) >= static_cast<uint64_t>(style.overlay.manual_check_hold_ms)) {
                    g_dpad_right_fired = true;
                    g_tracker.on_manual_check(t);
                }
            } else {
                g_dpad_right_down_ms = 0;
                g_dpad_right_fired = false;
            }
        }
        if (style.overlay.manual_check_vk > 0) {
            bool down = (GetAsyncKeyState(style.overlay.manual_check_vk) & 0x8000) != 0;
            if (down && !g_vk_was_down) {
                g_tracker.on_manual_check(t);
            }
            g_vk_was_down = down;
        }
    }

    // 2. Sample lightweight gameplay context at ~4 Hz on the script tick thread
    if (t - g_last_poll_ms < 250ull) return;
    g_last_poll_ms = t;

    ensure_natives_resolved();

    ccp::GameplayContext sample{};
    uint64_t r = 0;
    if (call_native_0(g_natives.player_id, r)) {
        sample.player_id = static_cast<int32_t>(r & 0xFFFFFFFFull);
        g_local_player_id.store(sample.player_id, std::memory_order_relaxed);
    }
    uint64_t ped = 0;
    if (call_native_0(g_natives.player_ped_id, r)) {
        ped = r;
    }

    if (sample.player_id >= 0) {
        if (call_native_1(g_natives.get_wanted_level, static_cast<uint64_t>(sample.player_id), r)) {
            sample.wanted_level = static_cast<int32_t>(r & 0xFFFFFFFFull);
        }
        if (call_native_1(g_natives.get_wanted_score, static_cast<uint64_t>(sample.player_id), r)) {
            uint32_t raw_i = static_cast<uint32_t>(r & 0xFFFFFFFFull);
            sample.wanted_score = static_cast<float>(raw_i);
        }
        uint64_t tv = 0, tl = 0, tc = 0;
        if (call_native_1(g_natives.get_temp_value, static_cast<uint64_t>(sample.player_id), tv) &&
            call_native_1(g_natives.get_temp_level, static_cast<uint64_t>(sample.player_id), tl)) {
            uint32_t bits = static_cast<uint32_t>(tv & 0xFFFFFFFFull);
            std::memcpy(&sample.temp_value, &bits, sizeof(float));
            sample.temp_level = static_cast<int32_t>(tl & 0xFFFFFFFFull);
            if (call_native_1(g_natives.get_temp_cond, static_cast<uint64_t>(sample.player_id), tc)) {
                sample.temp_condition = static_cast<int32_t>(tc & 0xFFFFFFFFull);
            }
            sample.has_temp_sample = true;
        }
    }

    if (call_native_0(g_natives.are_witnesses_active, r)) {
        sample.witnesses_active = (r & 1ull) != 0;
    }
    if (ped != 0) {
        if (call_native_1(g_natives.are_law_aware, ped, r)) {
            sample.law_aware = (r & 1ull) != 0;
        }
        if (call_native_1(g_natives.is_ped_shooting, ped, r)) {
            sample.shooting = (r & 1ull) != 0;
        }
        if (call_native_1(g_natives.is_ped_in_melee, ped, r)) {
            sample.melee = (r & 1ull) != 0;
        }
        if (call_native_2(g_natives.is_ped_in_any_vehicle, ped, 0, r)) {
            sample.in_vehicle = (r & 1ull) != 0;
        }
        if (sample.in_vehicle && call_native_1(g_natives.is_ped_operating_stolen, ped, r)) {
            sample.stolen_vehicle = (r & 1ull) != 0;
        }
        uint64_t mt = 0;
        if (sample.melee && call_native_1(g_natives.get_melee_target, ped, mt) && mt != 0) {
            uint64_t sk = 0, tk = 0;
            if ((call_native_1(g_natives.was_killed_by_stealth, mt, sk) && (sk & 1ull)) ||
                (call_native_1(g_natives.was_killed_by_takedown, mt, tk) && (tk & 1ull))) {
                g_tracker.mark_stealth_activity(t);
            }
        }
    }

    bool temp_changed = false;
    g_tracker.update_context(t, sample, temp_changed);
}

void __cdecl on_hud_draw(void*, const vise_draw_api_v1* draw) {
    if (!draw) return;
    const auto style = get_style_copy();
    if (!style.enabled || !style.overlay.enabled) return;

    auto snap = g_tracker.build_snapshot(now_ms(), style);
    if (!snap.visible) return;
    ccp::overlay::render(draw, snap, style.overlay);
}

bool host_has_abi_1_6(const vise_host_api_v1* host) {
    constexpr size_t kMinSize = offsetof(vise_host_api_v1, unregister_hook) + sizeof(void*);
    return host && host->size >= kMinSize && host->abi_major == VISE_ABI_MAJOR && host->abi_minor >= 6;
}

bool register_one_hook(
    const vise_host_api_v1* host,
    uint64_t rva,
    void* detour,
    void** orig_out,
    const uint8_t* exp_bytes,
    size_t exp_len,
    vise_handle_t* out_handle,
    const char* label
) {
    vise_hook_desc_v1 hd{};
    hd.size = sizeof(hd);
    hd.target_rva = rva;
    hd.detour = detour;
    hd.original = orig_out;
    hd.expected = exp_bytes;
    hd.expected_len = static_cast<uint32_t>(exp_len);
    vise_status_t st = host->register_hook(host->ctx, &hd, out_handle);
    if (st != VISE_OK) {
        log_msg(VISE_LOG_WARN, std::string("hook '") + label + "' failed (status=" + vise_status_name(st) + ")");
        return false;
    }
    return true;
}

void load_system_xinput() {
    wchar_t sys_dir[MAX_PATH]{};
    UINT n = GetSystemDirectoryW(sys_dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    std::wstring path = std::wstring(sys_dir, n) + L"\\xinput1_4.dll";
    g_sys_xinput = LoadLibraryW(path.c_str());
    if (!g_sys_xinput) {
        path = std::wstring(sys_dir, n) + L"\\xinput1_3.dll";
        g_sys_xinput = LoadLibraryW(path.c_str());
    }
    if (g_sys_xinput) {
        g_xinput_get_state = reinterpret_cast<XInputGetStateFn>(
            reinterpret_cast<void*>(GetProcAddress(g_sys_xinput, "XInputGetState"))
        );
    }
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!host || !info) {
        return VISE_ERR_INVALID_ARG;
    }
    if (!host_has_abi_1_6(host)) {
        return VISE_ERR_ABI_MISMATCH;
    }

    g_host = host;

    info->size      = sizeof(vise_plugin_info_v1);
    info->abi_major = VISE_ABI_MAJOR;
    info->abi_minor = 6;
    info->name      = {kPluginName, std::strlen(kPluginName)};
    info->version   = {kPluginVersion, std::strlen(kPluginVersion)};
    info->author    = {kPluginAuthor, std::strlen(kPluginAuthor)};

    int32_t has_hooks = 0;
    const char* cap_hooks = "hooks";
    if (host->query_capability(host->ctx, {cap_hooks, std::strlen(cap_hooks)}, &has_hooks) != VISE_OK || !has_hooks) {
        log_msg(VISE_LOG_ERROR, "host does not expose 'hooks' capability");
        return VISE_ERR_NOT_SUPPORTED;
    }

    vise_target_image_info_v1 img{};
    img.size = sizeof(img);
    if (host->target_image(host->ctx, &img) != VISE_OK) {
        log_msg(VISE_LOG_ERROR, "no matched target image");
        return VISE_ERR_UNAVAILABLE;
    }
    if (img.coff_timestamp != kExpectedCoffTimestamp) {
        log_msg(VISE_LOG_WARN, "unsupported COFF timestamp (expected 0x6AF783D4 for GTA VI 1.0.2.1); refusing to hook");
        return VISE_ERR_NOT_SUPPORTED;
    }

    g_settings_path = compute_settings_path();
    std::string cfg_msg;
    ccp::load_settings(g_settings_path, g_style, cfg_msg);
    std::error_code ec;
    g_settings_mtime = std::filesystem::last_write_time(g_settings_path, ec);
    g_last_cfg_check_ms = now_ms();
    log_msg(VISE_LOG_INFO, cfg_msg);

    if (!g_style.enabled) {
        log_msg(VISE_LOG_INFO, "disabled in settings.json; no hooks installed");
        return VISE_OK;
    }

    if (!register_one_hook(host, kRvaGfxHeaderRead, reinterpret_cast<void*>(&hook_gfx_header_read),
                           reinterpret_cast<void**>(&g_orig_gfx_hdr_read),
                           kExpGfxHdrRead, sizeof(kExpGfxHdrRead), &g_hook_gfx_hdr, "GFxHeaderRead")) {
        return VISE_ERR_NOT_SUPPORTED;
    }

    // Optional v0.2 reason-tracking hooks (non-fatal if another plugin claimed one)
    bool h_delta = register_one_hook(host, kRvaTempDeltaCore, reinterpret_cast<void*>(&hook_temp_delta_core),
                                     reinterpret_cast<void**>(&g_orig_temp_delta_core),
                                     kExpTempDeltaCore, sizeof(kExpTempDeltaCore), &g_hook_temp_delta, "TempDeltaCore");
    bool h_ui = register_one_hook(host, kRvaTempUiTrigger, reinterpret_cast<void*>(&hook_temp_ui_trigger),
                                  reinterpret_cast<void**>(&g_orig_temp_ui_trigger),
                                  kExpTempUiTrigger, sizeof(kExpTempUiTrigger), &g_hook_temp_ui, "TempUiTrigger");
    bool h_evt = register_one_hook(host, kRvaTempEvtCtor, reinterpret_cast<void*>(&hook_temp_evt_ctor),
                                   reinterpret_cast<void**>(&g_orig_temp_evt_ctor),
                                   kExpTempEvtCtor, sizeof(kExpTempEvtCtor), &g_hook_temp_evt, "TempEvtCtor");

    load_system_xinput();

    if (host->register_tick) {
        host->register_tick(host->ctx, &on_tick, nullptr, &g_tick_handle);
    }

    int32_t has_overlay = 0;
    const char* cap_ov = "overlay_draw";
    bool ov_ok = false;
    if (host->register_hud &&
        host->query_capability(host->ctx, {cap_ov, std::strlen(cap_ov)}, &has_overlay) == VISE_OK && has_overlay) {
        ov_ok = (host->register_hud(host->ctx, &on_hud_draw, nullptr, &g_hud_handle) == VISE_OK);
    }

    log_msg(VISE_LOG_INFO,
            std::string("v0.5.0 active — hd_icon_hook=ok reason_hooks=[delta=") + (h_delta ? "ok" : "skip") +
            ",ui=" + (h_ui ? "ok" : "skip") +
            ",evt=" + (h_evt ? "ok" : "skip") +
            "] overlay=" + (ov_ok ? "ok" : "unavailable") +
            " xinput=" + (g_xinput_get_state ? "ok" : "none"));
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (host) {
        if (vise_handle_valid(g_hud_handle) && host->unregister_hud) {
            host->unregister_hud(host->ctx, g_hud_handle);
            g_hud_handle = {};
        }
        if (vise_handle_valid(g_tick_handle) && host->unregister_tick) {
            host->unregister_tick(host->ctx, g_tick_handle);
            g_tick_handle = {};
        }
        if (vise_handle_valid(g_hook_temp_evt) && host->unregister_hook) {
            host->unregister_hook(host->ctx, g_hook_temp_evt);
            g_hook_temp_evt = {};
        }
        if (vise_handle_valid(g_hook_temp_ui) && host->unregister_hook) {
            host->unregister_hook(host->ctx, g_hook_temp_ui);
            g_hook_temp_ui = {};
        }
        if (vise_handle_valid(g_hook_temp_delta) && host->unregister_hook) {
            host->unregister_hook(host->ctx, g_hook_temp_delta);
            g_hook_temp_delta = {};
        }
        if (vise_handle_valid(g_hook_gfx_hdr) && host->unregister_hook) {
            host->unregister_hook(host->ctx, g_hook_gfx_hdr);
            g_hook_gfx_hdr = {};
        }
    }
    g_xinput_get_state = nullptr;
    if (g_sys_xinput) {
        FreeLibrary(g_sys_xinput);
        g_sys_xinput = nullptr;
    }
    log_msg(VISE_LOG_INFO, "shutdown complete");
}
