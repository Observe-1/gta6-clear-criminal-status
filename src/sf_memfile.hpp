#pragma once

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ccp::sf {

// Verified against GTA VI 1.0.2.1 game_scarlett_master.exe SF::MemoryFile vtable at 0x146638C00
// and SF::RefCountImpl::AddRef (0x14503E5B0) / Release (0x14503E5C0):
//   +0x00: vptr
//   +0x08: volatile int32_t ref_count
struct SfFileVtable {
    void*       (__cdecl *dtor)(void* self, uint32_t flags);          // +0x00
    const char* (__cdecl *get_file_path)(const void* self);           // +0x08
    bool        (__cdecl *is_valid)(const void* self);                // +0x10
    bool        (__cdecl *is_writable)(const void* self);             // +0x18
    int32_t     (__cdecl *tell)(const void* self);                    // +0x20
    int64_t     (__cdecl *ltell)(const void* self);                   // +0x28
    int32_t     (__cdecl *get_length)(const void* self);              // +0x30
    int64_t     (__cdecl *lget_length)(const void* self);             // +0x38
    int32_t     (__cdecl *get_error_code)(const void* self);          // +0x40
    int32_t     (__cdecl *write)(void* self, const uint8_t*, int32_t);// +0x48
    int32_t     (__cdecl *read)(void* self, uint8_t* dst, int32_t n); // +0x50
    int32_t     (__cdecl *skip_bytes)(void* self, int32_t n);         // +0x58
    int32_t     (__cdecl *bytes_available)(const void* self);         // +0x60
    bool        (__cdecl *flush)(void* self);                         // +0x68
    int32_t     (__cdecl *seek)(void* self, int32_t off, int32_t org);// +0x70
    int64_t     (__cdecl *lseek)(void* self, int64_t off, int32_t o); // +0x78
    int32_t     (__cdecl *seek_to_begin)(void* self);                 // +0x80
    bool        (__cdecl *change_size)(void* self, int32_t new_size); // +0x88
    int32_t     (__cdecl *copy_from_stream)(void* self, void*, int32_t); // +0x90
    bool        (__cdecl *close)(void* self);                         // +0x98
};

struct SfFileHeader {
    const SfFileVtable* vtbl;
};

struct PatchedMemoryFile {
    const SfFileVtable* vtbl;     // +0x00
    std::atomic<int32_t> refs;    // +0x08 (matches lock inc/dec [rcx+0x8])
    uint32_t pad_;                // +0x0C
    std::vector<uint8_t> data;
    std::string path;
    int32_t pos = 0;
    bool valid = true;

    PatchedMemoryFile(std::vector<uint8_t> bytes, std::string file_path)
        : vtbl(&kVtable), refs(1), pad_(0), data(std::move(bytes)), path(std::move(file_path)) {}

    void add_ref() {
        refs.fetch_add(1, std::memory_order_relaxed);
    }

    void release() {
        if (refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            delete this;
        }
    }

    static PatchedMemoryFile* as(void* p) { return static_cast<PatchedMemoryFile*>(p); }
    static const PatchedMemoryFile* cas(const void* p) { return static_cast<const PatchedMemoryFile*>(p); }

    static void* __cdecl s_dtor(void* self, uint32_t flags) {
        auto* f = as(self);
        if (flags & 1u) {
            delete f;
            return f;
        }
        f->~PatchedMemoryFile();
        return f;
    }

    static const char* __cdecl s_get_file_path(const void* self) {
        return cas(self)->path.c_str();
    }

    static bool __cdecl s_is_valid(const void* self) {
        return cas(self)->valid;
    }

    static bool __cdecl s_is_writable(const void*) {
        return false;
    }

    static int32_t __cdecl s_tell(const void* self) {
        return cas(self)->pos;
    }

    static int64_t __cdecl s_ltell(const void* self) {
        return static_cast<int64_t>(cas(self)->pos);
    }

    static int32_t __cdecl s_get_length(const void* self) {
        return static_cast<int32_t>(cas(self)->data.size());
    }

    static int64_t __cdecl s_lget_length(const void* self) {
        return static_cast<int64_t>(cas(self)->data.size());
    }

    static int32_t __cdecl s_get_error_code(const void*) {
        return 0;
    }

    static int32_t __cdecl s_write(void*, const uint8_t*, int32_t) {
        return 0;
    }

    static int32_t __cdecl s_read(void* self, uint8_t* dst, int32_t n) {
        auto* f = as(self);
        if (!f->valid || n <= 0 || !dst) return 0;
        int32_t len = static_cast<int32_t>(f->data.size());
        if (f->pos < 0) f->pos = 0;
        if (f->pos >= len) return 0;
        int32_t avail = len - f->pos;
        int32_t to_copy = (n < avail) ? n : avail;
        std::memcpy(dst, f->data.data() + f->pos, static_cast<size_t>(to_copy));
        f->pos += to_copy;
        return to_copy;
    }

    static int32_t __cdecl s_skip_bytes(void* self, int32_t n) {
        auto* f = as(self);
        if (!f->valid || n <= 0) return 0;
        int32_t len = static_cast<int32_t>(f->data.size());
        if (f->pos < 0) f->pos = 0;
        if (f->pos >= len) return 0;
        int32_t avail = len - f->pos;
        int32_t delta = (n < avail) ? n : avail;
        f->pos += delta;
        return delta;
    }

    static int32_t __cdecl s_bytes_available(const void* self) {
        const auto* f = cas(self);
        if (!f->valid) return 0;
        int32_t len = static_cast<int32_t>(f->data.size());
        return (f->pos < len) ? (len - f->pos) : 0;
    }

    static bool __cdecl s_flush(void*) {
        return true;
    }

    static int32_t __cdecl s_seek(void* self, int32_t off, int32_t origin) {
        auto* f = as(self);
        int32_t len = static_cast<int32_t>(f->data.size());
        int32_t np = f->pos;
        if (origin == 0) {
            np = off;
        } else if (origin == 1) {
            np = f->pos + off;
        } else if (origin == 2) {
            // Scaleform SF::MemoryFile Seek_End (0x14459FA83): length - offset
            np = len - off;
        } else {
            return f->pos;
        }
        if (np < 0) np = 0;
        if (np > len) np = len;
        f->pos = np;
        return f->pos;
    }

    static int64_t __cdecl s_lseek(void* self, int64_t off, int32_t origin) {
        return static_cast<int64_t>(s_seek(self, static_cast<int32_t>(off), origin));
    }

    static int32_t __cdecl s_seek_to_begin(void* self) {
        return s_seek(self, 0, 0);
    }

    static bool __cdecl s_change_size(void*, int32_t) {
        return false;
    }

    static int32_t __cdecl s_copy_from_stream(void*, void*, int32_t) {
        return 0;
    }

    static bool __cdecl s_close(void* self) {
        as(self)->valid = false;
        return false;
    }

    static inline constexpr SfFileVtable kVtable = {
        &s_dtor,
        &s_get_file_path,
        &s_is_valid,
        &s_is_writable,
        &s_tell,
        &s_ltell,
        &s_get_length,
        &s_lget_length,
        &s_get_error_code,
        &s_write,
        &s_read,
        &s_skip_bytes,
        &s_bytes_available,
        &s_flush,
        &s_seek,
        &s_lseek,
        &s_seek_to_begin,
        &s_change_size,
        &s_copy_from_stream,
        &s_close,
    };
};

static_assert(offsetof(PatchedMemoryFile, vtbl) == 0x00, "vptr offset must be 0x00");
static_assert(offsetof(PatchedMemoryFile, refs) == 0x08, "refs offset must be 0x08");

} // namespace ccp::sf
