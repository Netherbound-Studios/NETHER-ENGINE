// nether::animation (animation.h): sprite-sheet animations from .anim.json (NETHER)
// or Aseprite's JSON export.

#include "nether/gfx/animation.h"

#include "core/json_internal.h"
#include "nether/core/array.h"
#include "nether/core/log.h"
#include "nether/core/memory.h"
#include "nether/gfx/draw.h"

#include <new>

namespace nether::animation {
namespace {

struct FrameRec {
    draw::Rect source;  // in the texture
    Vec2       offset;  // where the (maybe trimmed) source sits in the logical frame
};

struct AnimRec {
    u32  name;         // offset in strings
    u32  first, count;  // steps (frame + duration) in steps[]; ping-pong is expanded here
    u32  length;       // frames as authored (before ping-pong expansion)
    f32  total;        // seconds, one pass of the steps
    Loop loop;
};

struct Step {
    u32 frame;
    f32 seconds;
};

struct SheetData {
    gfx::Texture    texture;
    Vec2            size   = {16, 16};
    Vec2            origin = {0, 0};
    Array<FrameRec> frames;
    Array<Step>     steps;
    Array<AnimRec>  anims;
    Array<char>     strings;
};

struct Slot {
    SheetData* data;
    u16        generation;
};

Array<Slot> g_slots;
Array<u32>  g_free;
char        g_error[512] = "";

SheetData* data_of(Sheet sheet) {
    const u32 index = sheet.id & 0xFFFF;
    if (index == 0 || index > g_slots.size()) return nullptr;
    const Slot& s = g_slots[index - 1];
    return s.data && s.generation == (sheet.id >> 16) ? s.data : nullptr;
}

u32 add_str(SheetData& d, const char* text) {
    const u32   offset = d.strings.size();
    const usize len    = SDL_strlen(text);
    SDL_memcpy(d.strings.push_n(static_cast<u32>(len + 1)), text, len + 1);
    return offset;
}

const char* str(const SheetData& d, u32 offset) { return d.strings.data() + offset; }

// Adds an animation from `frames` (sheet frame indices) and their durations in seconds.
void add_animation(SheetData& d, const char* name, const u32* frames, const f32* seconds, u32 n, Loop loop, bool reverse) {
    AnimRec a = {add_str(d, name), d.steps.size(), 0, n, 0, loop};
    for (u32 i = 0; i < n; ++i) {
        const u32 k = reverse ? n - 1 - i : i;
        d.steps.push({frames[k], seconds[k]});
    }
    if (loop == Loop::PingPong && n > 2) {  // back down without repeating the ends: 0 1 2 3 2 1
        for (u32 i = n - 2; i >= 1; --i) {
            const u32 k = reverse ? n - 1 - i : i;
            d.steps.push({frames[k], seconds[k]});
        }
    }
    a.count = d.steps.size() - a.first;
    for (u32 i = 0; i < a.count; ++i) a.total += d.steps[a.first + i].seconds;
    d.anims.push(a);
}

Loop parse_loop(const char* s) {
    if (SDL_strcmp(s, "once") == 0) return Loop::Once;
    if (SDL_strcmp(s, "pingpong") == 0 || SDL_strcmp(s, "ping-pong") == 0) return Loop::PingPong;
    return Loop::Loop;
}

bool load_texture(SheetData& d, const char* dir, const char* image, const char* path) {
    char image_path[600];
    if (!image[0] || !json::join(dir, image, image_path, sizeof(image_path))) {
        SDL_snprintf(g_error, sizeof(g_error), "%s: %s", path, image[0] ? "the image is outside the game folder" : "no \"image\"");
        return false;
    }
    d.texture = gfx::load_texture(image_path, gfx::Filter::Nearest);  // no GPU (tests): logged, nothing drawn
    return true;
}

// NETHER's .anim.json
bool load_nether(SheetData& d, json::Value root, const char* dir, const char* path) {
    if (!load_texture(d, dir, json::text(root, "image"), path)) return false;
    const i32 fw = static_cast<i32>(json::num(root, "frame_width", 16)), fh = static_cast<i32>(json::num(root, "frame_height", 16));
    const i32 margin = static_cast<i32>(json::num(root, "margin")), spacing = static_cast<i32>(json::num(root, "spacing"));
    if (fw <= 0 || fh <= 0) {
        SDL_snprintf(g_error, sizeof(g_error), "%s: frame_width and frame_height must be positive", path);
        return false;
    }
    d.size   = {static_cast<f32>(fw), static_cast<f32>(fh)};
    d.origin = {static_cast<f32>(json::at(json::get(root, "origin"), 0)), static_cast<f32>(json::at(json::get(root, "origin"), 1))};
    // the grid: from the image size (or "columns"/"rows" when there's no GPU to ask)
    i32 columns = static_cast<i32>(json::num(root, "columns", 0)), rows = static_cast<i32>(json::num(root, "rows", 0));
    if (d.texture.id) {
        const i32 tw = static_cast<i32>(gfx::texture_width(d.texture)), th = static_cast<i32>(gfx::texture_height(d.texture));
        columns      = (tw - margin * 2 + spacing) / (fw + spacing);
        rows         = (th - margin * 2 + spacing) / (fh + spacing);
    }
    if (columns <= 0 || rows <= 0) {  // unknown: allow whatever the animations reference
        columns = 64;
        rows    = 64;
    }
    for (i32 r = 0; r < rows; ++r) {
        for (i32 c = 0; c < columns; ++c) {
            d.frames.push({{static_cast<f32>(margin + c * (fw + spacing)), static_cast<f32>(margin + r * (fh + spacing)), static_cast<f32>(fw),
                            static_cast<f32>(fh)},
                           {0, 0}});
        }
    }
    size_t      i, max;
    json::Value a;
    yyjson_arr_foreach(json::get(root, "animations"), i, max, a) {
        json::Value frames    = json::get(a, "frames");
        json::Value durations = json::get(a, "durations");
        const u32   n         = frames && yyjson_is_arr(frames) ? static_cast<u32>(yyjson_arr_size(frames)) : 0;
        if (n == 0) continue;
        const f32 fps = static_cast<f32>(json::num(a, "fps", 10));
        Array<u32> idx;
        Array<f32> secs;
        for (u32 k = 0; k < n; ++k) {
            const u32 f = static_cast<u32>(json::at(frames, k));
            if (f >= d.frames.size()) {
                SDL_snprintf(g_error, sizeof(g_error), "%s: animation '%s' uses frame %u; the sheet has %u", path, json::text(a, "name"), f,
                             d.frames.size());
                return false;
            }
            idx.push(f);
            const f64 ms = json::at(durations, k, 0);
            secs.push(ms > 0 ? static_cast<f32>(ms / 1000.0) : (fps > 0 ? 1.0f / fps : 0.1f));
        }
        add_animation(d, json::text(a, "name"), idx.data(), secs.data(), n, parse_loop(json::text(a, "loop")), false);
    }
    return true;
}

// Aseprite's JSON (array or hash frames, meta.frameTags)
bool load_aseprite(SheetData& d, json::Value root, const char* dir, const char* path) {
    json::Value meta = json::get(root, "meta");
    if (!load_texture(d, dir, json::text(meta, "image"), path)) return false;
    json::Value frames = json::get(root, "frames");
    Array<f32>  secs;
    auto        add_frame = [&](json::Value f) {
        json::Value r = json::get(f, "frame"), sss = json::get(f, "spriteSourceSize"), ss = json::get(f, "sourceSize");
        if (json::flag(f, "rotated")) NETHER_WARN("animation: %s: rotated frames aren't supported (export without rotation)", path);
        d.frames.push({{static_cast<f32>(json::num(r, "x")), static_cast<f32>(json::num(r, "y")), static_cast<f32>(json::num(r, "w")),
                        static_cast<f32>(json::num(r, "h"))},
                       {static_cast<f32>(json::num(sss, "x")), static_cast<f32>(json::num(sss, "y"))}});
        if (d.frames.size() == 1) d.size = {static_cast<f32>(json::num(ss, "w", 16)), static_cast<f32>(json::num(ss, "h", 16))};
        secs.push(static_cast<f32>(json::num(f, "duration", 100) / 1000.0));
    };
    size_t      i, max;
    json::Value f, key;
    if (frames && yyjson_is_arr(frames)) {
        yyjson_arr_foreach(frames, i, max, f) add_frame(f);
    } else if (frames && yyjson_is_obj(frames)) {
        yyjson_obj_foreach(frames, i, max, key, f) add_frame(f);
    }
    if (d.frames.empty()) {
        SDL_snprintf(g_error, sizeof(g_error), "%s: no frames", path);
        return false;
    }
    Array<u32> idx;
    json::Value tags = json::get(meta, "frameTags");
    if (tags && yyjson_is_arr(tags) && yyjson_arr_size(tags) > 0) {
        json::Value tag;
        yyjson_arr_foreach(tags, i, max, tag) {
            const u32   from = static_cast<u32>(json::num(tag, "from")), to = static_cast<u32>(json::num(tag, "to"));
            const char* dirn = json::text(tag, "direction");
            if (from > to || to >= d.frames.size()) continue;
            idx.clear();
            Array<f32> s;
            for (u32 k = from; k <= to; ++k) {
                idx.push(k);
                s.push(secs[k]);
            }
            const bool reverse = SDL_strcmp(dirn, "reverse") == 0 || SDL_strcmp(dirn, "pingpong_reverse") == 0;
            const Loop loop = SDL_strstr(dirn, "pingpong") ? Loop::PingPong : Loop::Loop;
            add_animation(d, json::text(tag, "name"), idx.data(), s.data(), idx.size(), loop, reverse);
        }
    } else {  // no tags: every frame, as "default"
        for (u32 k = 0; k < d.frames.size(); ++k) idx.push(k);
        add_animation(d, "default", idx.data(), secs.data(), idx.size(), Loop::Loop, false);
    }
    return true;
}

// The step shown at `time` seconds, and whether a "once" animation is over.
const Step* step_at(const SheetData& d, const AnimRec& a, f32 time) {
    if (a.count == 0) return nullptr;
    f32 t = time;
    if (a.loop == Loop::Once) {
        if (t >= a.total) return &d.steps[a.first + a.count - 1];
    } else if (a.total > 0) {
        t = SDL_fmodf(t, a.total);
        if (t < 0) t += a.total;
    }
    for (u32 i = 0; i < a.count; ++i) {
        const Step& s = d.steps[a.first + i];
        if (t < s.seconds) return &s;
        t -= s.seconds;
    }
    return &d.steps[a.first + a.count - 1];
}

}  // namespace

const char* error() { return g_error; }

Sheet load(const char* path) {
    g_error[0] = '\0';
    char        dir[512];
    yyjson_doc* doc = path ? json::read(path, g_error, sizeof(g_error)) : nullptr;
    if (!doc) {
        if (!path) SDL_strlcpy(g_error, "no path", sizeof(g_error));
        NETHER_ERROR("animation: %s", g_error);
        return {};
    }
    json::dir_of(path, dir, sizeof(dir));
    json::Value root = yyjson_doc_get_root(doc);
    SheetData*  d    = new (mem::alloc(sizeof(SheetData), alignof(SheetData))) SheetData();
    const bool  aseprite = json::has(root, "frames") && json::has(root, "meta");
    bool        ok       = false;
    if (aseprite) {
        ok = load_aseprite(*d, root, dir, path);
    } else if (json::has(root, "animations") || json::has(root, "frame_width")) {
        ok = load_nether(*d, root, dir, path);
    } else {
        SDL_snprintf(g_error, sizeof(g_error), "%s: not an animation sheet (.anim.json, or Aseprite's JSON export)", path);
    }
    yyjson_doc_free(doc);
    if (!ok) {
        NETHER_ERROR("animation: %s", g_error);
        gfx::destroy_texture(d->texture);
        d->~SheetData();
        mem::free(d);
        return {};
    }
    u32 index;
    if (!g_free.empty()) {
        index = g_free.back();
        g_free.pop();
    } else {
        index = g_slots.size();
        g_slots.push({nullptr, 1});
    }
    g_slots[index].data = d;
    return {(static_cast<u32>(g_slots[index].generation) << 16) | (index + 1)};
}

void destroy(Sheet sheet) {
    SheetData* d = data_of(sheet);
    if (!d) return;
    gfx::destroy_texture(d->texture);
    d->~SheetData();
    mem::free(d);
    Slot& s      = g_slots[(sheet.id & 0xFFFF) - 1];
    s.data       = nullptr;
    s.generation = static_cast<u16>(s.generation == 0xFFFF ? 1 : s.generation + 1);
    g_free.push((sheet.id & 0xFFFF) - 1);
}

bool valid(Sheet sheet) { return data_of(sheet) != nullptr; }

gfx::Texture texture(Sheet sheet) {
    const SheetData* d = data_of(sheet);
    return d ? d->texture : gfx::Texture{};
}

Vec2 frame_size(Sheet sheet) {
    const SheetData* d = data_of(sheet);
    return d ? d->size : Vec2{};
}

Vec2 origin(Sheet sheet) {
    const SheetData* d = data_of(sheet);
    return d ? d->origin : Vec2{};
}

u32 frame_count(Sheet sheet) {
    const SheetData* d = data_of(sheet);
    return d ? d->frames.size() : 0;
}

u32 animation_count(Sheet sheet) {
    const SheetData* d = data_of(sheet);
    return d ? d->anims.size() : 0;
}

const char* animation_name(Sheet sheet, u32 index) {
    const SheetData* d = data_of(sheet);
    return d && index < d->anims.size() ? str(*d, d->anims[index].name) : "";
}

i32 find_animation(Sheet sheet, const char* name) {
    const SheetData* d = data_of(sheet);
    for (u32 i = 0; d && name && i < d->anims.size(); ++i) {
        if (SDL_strcmp(str(*d, d->anims[i].name), name) == 0) return static_cast<i32>(i);
    }
    return -1;
}

u32 animation_length(Sheet sheet, u32 index) {
    const SheetData* d = data_of(sheet);
    return d && index < d->anims.size() ? d->anims[index].length : 0;
}

f32 animation_duration(Sheet sheet, u32 index) {
    const SheetData* d = data_of(sheet);
    return d && index < d->anims.size() ? d->anims[index].total : 0.0f;
}

Loop animation_loop(Sheet sheet, u32 index) {
    const SheetData* d = data_of(sheet);
    return d && index < d->anims.size() ? d->anims[index].loop : Loop::Loop;
}

void play(Player& p, const char* name, bool restart) {
    const i32 index = find_animation(p.sheet, name);
    if (index < 0) {
        if (valid(p.sheet)) NETHER_WARN("animation: no animation named '%s'", name ? name : "(null)");
        return;
    }
    if (index != p.animation || restart) {
        p.animation = index;
        p.time      = 0.0f;
        p.finished  = false;
    }
}

bool update(Player& p, f32 dt) {
    const SheetData* d = data_of(p.sheet);
    if (!d || p.paused || p.animation < 0 || static_cast<u32>(p.animation) >= d->anims.size()) return false;
    const AnimRec& a = d->anims[static_cast<u32>(p.animation)];
    if (p.finished || a.total <= 0) return false;
    p.time += dt * p.speed;
    if (a.loop == Loop::Once) {
        if (p.time >= a.total) {
            p.time     = a.total;
            p.finished = true;
            return true;
        }
        return false;
    }
    if (p.time >= a.total) {  // wrapped around
        p.time = SDL_fmodf(p.time, a.total);
        return true;
    }
    if (p.time < 0) p.time = a.total + SDL_fmodf(p.time, a.total);  // negative speed plays backwards
    return false;
}

u32 frame(const Player& p) {
    const SheetData* d = data_of(p.sheet);
    if (!d || p.animation < 0 || static_cast<u32>(p.animation) >= d->anims.size()) return 0;
    const AnimRec& a = d->anims[static_cast<u32>(p.animation)];
    const Step*    s = step_at(*d, a, p.time);
    return s ? static_cast<u32>(s - &d->steps[a.first]) : 0;
}

u32 sheet_frame(const Player& p) {
    const SheetData* d = data_of(p.sheet);
    if (!d || p.animation < 0 || static_cast<u32>(p.animation) >= d->anims.size()) return 0;
    const Step* s = step_at(*d, d->anims[static_cast<u32>(p.animation)], p.time);
    return s ? s->frame : 0;
}

void draw_frame(Sheet sheet, u32 index, Vec2 position, const DrawOptions& o) {
    const SheetData* d = data_of(sheet);
    if (!d || index >= d->frames.size() || d->texture.id == 0) return;
    const FrameRec& f = d->frames[index];
    // a flipped frame is mirrored inside its logical frame (trimmed frames move too)
    Vec2 offset = f.offset;
    if (o.flip_x) offset.x = d->size.x - f.offset.x - f.source.w;
    if (o.flip_y) offset.y = d->size.y - f.offset.y - f.source.h;
    const Vec2 pivot = {d->origin.x * d->size.x, d->origin.y * d->size.y};  // in the logical frame
    draw::Sprite s;
    s.texture  = d->texture;
    s.source   = f.source;
    s.size     = {f.source.w * o.scale.x, f.source.h * o.scale.y};
    s.origin   = {f.source.w > 0 ? (pivot.x - offset.x) / f.source.w : 0, f.source.h > 0 ? (pivot.y - offset.y) / f.source.h : 0};
    s.position = position;
    s.rotation = o.rotation;
    s.flip_x   = o.flip_x;
    s.flip_y   = o.flip_y;
    s.color    = o.color;
    draw::sprite(s);
}

void draw(const Player& p, Vec2 position, const DrawOptions& o) { draw_frame(p.sheet, sheet_frame(p), position, o); }

namespace detail {

void shutdown() {
    for (u32 i = 0; i < g_slots.size(); ++i) {
        if (g_slots[i].data) destroy({(static_cast<u32>(g_slots[i].generation) << 16) | (i + 1)});
    }
    g_slots.reset();
    g_free.reset();
}

}  // namespace detail
}  // namespace nether::animation
