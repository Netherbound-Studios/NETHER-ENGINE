#pragma once

// JSON for engine loaders (tilemaps, animation sheets): yyjson, allocating through
// nether::mem, plus small accessors that tolerate missing keys and wrong types.

#include "nether/core/types.h"

#include <yyjson.h>

namespace nether::json {

using Value = yyjson_val*;

// Reads and parses an asset. On failure returns null and writes why into `error`.
// Free the document with yyjson_doc_free.
yyjson_doc* read(const char* asset_path, char* error, usize error_size);

inline Value get(Value o, const char* key) { return o && yyjson_is_obj(o) ? yyjson_obj_get(o, key) : nullptr; }
inline bool  has(Value o, const char* key) {
    const Value v = get(o, key);
    return v && !yyjson_is_null(v);
}
inline f64 num(Value o, const char* key, f64 fallback = 0) {
    const Value v = get(o, key);
    return v && yyjson_is_num(v) ? yyjson_get_num(v) : fallback;
}
inline bool flag(Value o, const char* key, bool fallback = false) {
    const Value v = get(o, key);
    return v && yyjson_is_bool(v) ? yyjson_get_bool(v) : fallback;
}
inline const char* text(Value o, const char* key) {
    const Value v = get(o, key);
    return v && yyjson_is_str(v) ? yyjson_get_str(v) : "";
}
inline f64 at(Value array, size_t i, f64 fallback = 0) {
    const Value v = array && yyjson_is_arr(array) ? yyjson_arr_get(array, i) : nullptr;
    return v && yyjson_is_num(v) ? yyjson_get_num(v) : fallback;
}

// Asset paths: the folder of a path with its slash ("maps/a.tmj" -> "maps/"), and
// folder + relative path with "." and ".." resolved; false if it leaves the game folder.
void dir_of(const char* path, char* out, usize size);
bool join(const char* dir, const char* rel, char* out, usize size);

}  // namespace nether::json
