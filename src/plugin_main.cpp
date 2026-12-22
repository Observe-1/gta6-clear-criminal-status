#include "../include/vise.h"
#include "config.hpp"
#include "sf_memfile.hpp"
#include "swf_patcher.hpp"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace {

constexpr const char* kPluginName    = "ClearerCriminalProfile";
constexpr const char* kPluginVersion = "0.1.0";
constexpr const char* kPluginAuthor  = "Observe-1";

// GTA VI 1.0.2.1 Xbox Series / VODKA build constants
constexpr uint32_t kExpectedCoffTimestamp = 0x6AF783D4u;
constexpr uint64_t kRvaGfxHeaderRead      = 0x01B93640ull;
constexpr uint8_t  kExpectedGfxHdrRead[]  = {
    0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57,
    0x55, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B
};

using GfxHeaderReadFn = uint8_t(__cdecl*)(void* stream, void* sf_file, void* zlib, void* heap);

const vise_host_api_v1* g_host = nullptr;
vise_handle_t g_hook_gfx_hdr{};
GfxHeaderReadFn g_orig_gfx_hdr_read = nullptr;
ccp::ResolvedStyle g_style;

void log_msg(vise_log_level_t level, const std::string& text) {
    if (!g_host || !g_host->log) return;
    std::string full = std::string("[ClearerCriminalProfile] ") + text;
    vise_str_view_t v{full.data(), full.size()};
    g_host->log(g_host->ctx, level, v);
}

std::filesystem::path get_settings_path() {
    HMODULE self = nullptr;
    GetModuleHandleExW(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&get_settings_path),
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

uint8_t __cdecl hook_gfx_header_read(void* stream, void* sf_file, void* zlib, void* heap) {
    if (!g_orig_gfx_hdr_read) return 0;
    if (!g_style.enabled || !sf_file) {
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
    int32_t got = hdr->vtbl->read(sf_file, magic8, 8);
    if (got != 8) {
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    uint32_t declared_len = 0;
    bool size_match = ccp::swf::is_candidate_gfx_header(magic8, declared_len);
    bool path_match = (magic8[0] == 'G' && magic8[1] == 'F' && magic8[2] == 'X') &&
                      ccp::swf::is_candidate_gfx_path(path_str.c_str()) &&
                      declared_len >= 65536u && declared_len <= 16u * 1024u * 1024u;

    if (!size_match && !path_match) {
        if (g_style.debug_log && magic8[0] == 'G' && magic8[1] == 'F' && magic8[2] == 'X') {
            log_msg(VISE_LOG_DEBUG, "skip GFx len=" + std::to_string(declared_len) + " path='" + path_str + "'");
        }
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    std::vector<uint8_t> buf(declared_len);
    std::memcpy(buf.data(), magic8, 8);
    uint32_t rem = declared_len - 8u;
    int32_t nread = hdr->vtbl->read(sf_file, buf.data() + 8, static_cast<int32_t>(rem));
    if (nread != static_cast<int32_t>(rem)) {
        log_msg(VISE_LOG_WARN, "short read on candidate GFx len=" + std::to_string(declared_len) +
                               " got=" + std::to_string(nread) + " path='" + path_str + "'");
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    ccp::swf::PatchStats stats = ccp::swf::patch_gfx_in_place(buf.data(), buf.size(), g_style);
    if (!stats.recognized || !stats.modified) {
        if (g_style.debug_log) {
            log_msg(VISE_LOG_DEBUG, "no changes for GFx len=" + std::to_string(declared_len) + " path='" + path_str + "'");
        }
        hdr->vtbl->seek(sf_file, start_pos, 0);
        return g_orig_gfx_hdr_read(stream, sf_file, zlib, heap);
    }

    std::string shapes_str;
    for (size_t i = 0; i < stats.edited_shapes.size(); ++i) {
        if (i) shapes_str += ",";
        shapes_str += "c" + std::to_string(stats.edited_shapes[i]);
    }
    log_msg(VISE_LOG_INFO,
            "patched " + stats.movie_kind +
            " (" + std::to_string(declared_len) + " B, preset=" + g_style.preset_name +
            ", recolored=" + std::to_string(stats.recolored_slots) +
            ", shapes=[" + shapes_str + "])");

    // Pass refcounted in-memory SF::MemoryFile-compatible stream to Scaleform.
    // Scaleform AddRefs it inside Stream::Initialize and deletes it on Release when done.
    auto* mem_file = new ccp::sf::PatchedMemoryFile(std::move(buf), std::move(path_str));
    uint8_t ok = g_orig_gfx_hdr_read(stream, mem_file, zlib, heap);
    mem_file->release();
    return ok;
}

bool host_has_abi_1_6(const vise_host_api_v1* host) {
    constexpr size_t kMinSize = offsetof(vise_host_api_v1, unregister_hook) + sizeof(void*);
    return host && host->size >= kMinSize && host->abi_major == VISE_ABI_MAJOR && host->abi_minor >= 6;
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info) {
    if (!host || !info || info->size < sizeof(vise_plugin_info_v1)) {
        return VISE_ERR_INVALID_ARG;
    }
    if (!host_has_abi_1_6(host)) {
        return VISE_ERR_ABI_MISMATCH;
    }

    g_host = host;

    info->abi_major = VISE_ABI_MAJOR;
    info->abi_minor = 6;
    info->name    = {kPluginName, std::strlen(kPluginName)};
    info->version = {kPluginVersion, std::strlen(kPluginVersion)};
    info->author  = {kPluginAuthor, std::strlen(kPluginAuthor)};

    // Verify hooks capability
    int32_t has_hooks = 0;
    const char* cap_hooks = "hooks";
    if (host->query_capability(host->ctx, {cap_hooks, std::strlen(cap_hooks)}, &has_hooks) != VISE_OK || !has_hooks) {
        log_msg(VISE_LOG_ERROR, "host does not expose 'hooks' capability");
        return VISE_ERR_NOT_SUPPORTED;
    }

    // Verify matched target build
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

    // Load or generate settings.json
    const auto cfg_path = get_settings_path();
    std::string cfg_msg;
    ccp::load_settings(cfg_path, g_style, cfg_msg);
    log_msg(VISE_LOG_INFO, cfg_msg);

    if (!g_style.enabled) {
        log_msg(VISE_LOG_INFO, "disabled in settings.json; no hooks installed");
        return VISE_OK;
    }

    vise_hook_desc_v1 hd{};
    hd.size = sizeof(hd);
    hd.flags = 0;
    hd.target_rva = kRvaGfxHeaderRead;
    hd.detour = reinterpret_cast<void*>(&hook_gfx_header_read);
    hd.original = reinterpret_cast<void**>(&g_orig_gfx_hdr_read);
    hd.expected = kExpectedGfxHdrRead;
    hd.expected_len = static_cast<uint32_t>(sizeof(kExpectedGfxHdrRead));
    hd.reserved = 0;

    vise_status_t st = host->register_hook(host->ctx, &hd, &g_hook_gfx_hdr);
    if (st != VISE_OK) {
        log_msg(VISE_LOG_ERROR, std::string("failed to hook GFx header reader (status=") + vise_status_name(st) + ")");
        return st;
    }

    log_msg(VISE_LOG_INFO, "v0.1.0 active — in-memory Scaleform GFx hook installed (zero RPF replacement)");
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host) {
    if (host && vise_handle_valid(g_hook_gfx_hdr) && host->unregister_hook) {
        host->unregister_hook(host->ctx, g_hook_gfx_hdr);
        g_hook_gfx_hdr = {};
    }
    log_msg(VISE_LOG_INFO, "shutdown complete");
}
