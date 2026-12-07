// json_internal.h: yyjson through nether::mem, and asset path helpers.

#include "core/json_internal.h"

#include "nether/core/array.h"
#include "nether/core/fs.h"
#include "nether/core/memory.h"

#include <SDL3/SDL_stdinc.h>

namespace nether::json {
namespace {

void* json_malloc(void*, size_t size) { return mem::alloc(size); }
void* json_realloc(void*, void* ptr, size_t old_size, size_t size) {
    void* block = mem::alloc(size);
    if (block && ptr) SDL_memcpy(block, ptr, old_size < size ? old_size : size);
    mem::free(ptr);
    return block;
}
void json_free(void*, void* ptr) { mem::free(ptr); }
const yyjson_alc kAlloc = {json_malloc, json_realloc, json_free, nullptr};

}  // namespace

yyjson_doc* read(const char* path, char* error, usize error_size) {
    Array<u8> bytes;
    if (!fs::read_asset(path, bytes)) {
        SDL_snprintf(error, error_size, "cannot read '%s'", path);
        return nullptr;
    }
    yyjson_read_err err;
    yyjson_doc*     doc = yyjson_read_opts(reinterpret_cast<char*>(bytes.data()), bytes.size(), YYJSON_READ_NOFLAG, &kAlloc, &err);
    if (!doc) {
        SDL_snprintf(error, error_size, "'%s' is not valid JSON: %s (at byte %u)", path, err.msg ? err.msg : "?",
                     static_cast<unsigned>(err.pos));
    }
    return doc;
}

void dir_of(const char* path, char* out, usize size) {
    SDL_strlcpy(out, path, size);
    char* slash = SDL_strrchr(out, '/');
    if (slash) slash[1] = '\0';
    else out[0] = '\0';
}

bool join(const char* dir, const char* rel, char* out, usize size) {
    char joined[600];
    SDL_snprintf(joined, sizeof(joined), "%s%s", dir, rel);
    for (char* c = joined; *c; ++c) {
        if (*c == '\\') *c = '/';
    }
    const char* parts[64];
    usize       lens[64];
    int         count = 0;
    for (char* p = joined; *p;) {
        char*       end = SDL_strchr(p, '/');
        const usize len = end ? static_cast<usize>(end - p) : SDL_strlen(p);
        if (len == 0 || (len == 1 && p[0] == '.')) {
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (count == 0) return false;
            --count;
        } else if (count < 64) {
            parts[count]  = p;
            lens[count++] = len;
        }
        p += len + (end ? 1 : 0);
    }
    usize n = 0;
    for (int i = 0; i < count && n + lens[i] + 1 < size; ++i) {
        if (i) out[n++] = '/';
        SDL_memcpy(out + n, parts[i], lens[i]);
        n += lens[i];
    }
    out[n] = '\0';
    return true;
}

}  // namespace nether::json
