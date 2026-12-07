// `nether animate <image.png | sheet.anim.json>`: the animation editor (Dear ImGui).
//
// Edits NETHER's .anim.json (see nether/gfx/animation.h): the frame grid, the origin,
// and named animations (frames clicked on the sheet, speed, looping, per-frame
// durations), with a live preview. Saves with Ctrl+S, and on close when changed.

#include "tools.h"

#include "nether/devui/devui.h"
#include "nether/nether.h"

#include <SDL3/SDL.h>
#include <yyjson.h>

#include <stdio.h>

using namespace nether;

namespace {

constexpr u32 kMaxAnims  = 64;
constexpr u32 kMaxFrames = 256;
constexpr const char* kLoops[] = {"loop", "once", "pingpong"};

struct EditAnim {
    char name[48];
    u16  frames[kMaxFrames];
    u16  durations[kMaxFrames];  // milliseconds, when `custom`
    u32  count;
    i32  fps;
    i32  loop;  // index into kLoops
    bool custom;
};

struct Editor {
    char         sheet_path[1100];  // the .anim.json, on disk
    char         sheet_dir[1024];   // its folder, with the slash
    char         image[256];        // relative to the sheet's folder
    gfx::Texture texture;
    i32          tex_w = 0, tex_h = 0;
    i32          fw = 16, fh = 16, margin = 0, spacing = 0;
    f32          ox = 0.5f, oy = 1.0f;
    EditAnim     anims[kMaxAnims];
    u32          count    = 0;
    i32          selected = -1;
    bool         dirty    = false;
    bool         was_dirty = true;  // forces the first title update
    // view state
    f32  zoom = 4.0f, preview_zoom = 6.0f;
    bool playing = true, flip = false;
    f32  preview_time = 0.0f;
    i32  last_clicked = -1;
    char status[200] = "";
    f64  status_until = 0;
    // testing: --frames N quits after N frames; --snapshot file.ppm saves the last one
    u64          frames_limit = 0;
    char         snapshot[1024] = "";
    gfx::Texture snapshot_target;
    bool         save_and_quit = false;  // --save: load, save again, quit (tests the writer)
};
Editor* g_ed = nullptr;

void set_status(const char* text) {
    SDL_strlcpy(g_ed->status, text, sizeof(g_ed->status));
    g_ed->status_until = nether::time_seconds() + 3.0;
}

i32 columns() { return g_ed->fw + g_ed->spacing > 0 ? SDL_max(0, (g_ed->tex_w - g_ed->margin * 2 + g_ed->spacing) / (g_ed->fw + g_ed->spacing)) : 0; }
i32 rows() { return g_ed->fh + g_ed->spacing > 0 ? SDL_max(0, (g_ed->tex_h - g_ed->margin * 2 + g_ed->spacing) / (g_ed->fh + g_ed->spacing)) : 0; }

// A frame's rectangle in the image, in pixels.
void frame_rect(i32 frame, f32& x, f32& y) {
    const i32 cols = SDL_max(1, columns());
    x              = static_cast<f32>(g_ed->margin + (frame % cols) * (g_ed->fw + g_ed->spacing));
    y              = static_cast<f32>(g_ed->margin + (frame / cols) * (g_ed->fh + g_ed->spacing));
}

ImVec2 uv(f32 x, f32 y) { return {x / static_cast<f32>(SDL_max(1, g_ed->tex_w)), y / static_cast<f32>(SDL_max(1, g_ed->tex_h))}; }

EditAnim* current() { return g_ed->selected >= 0 && static_cast<u32>(g_ed->selected) < g_ed->count ? &g_ed->anims[g_ed->selected] : nullptr; }

EditAnim* add_anim(const char* name) {
    if (g_ed->count >= kMaxAnims) return nullptr;
    EditAnim& a = g_ed->anims[g_ed->count];
    a           = {};
    SDL_strlcpy(a.name, name, sizeof(a.name));
    a.fps        = 10;
    g_ed->selected = static_cast<i32>(g_ed->count++);
    g_ed->dirty    = true;
    return &a;
}

void unique_name(const char* base, char* out, usize size) {
    for (int n = 1;; ++n) {
        if (n == 1) SDL_strlcpy(out, base, size);
        else SDL_snprintf(out, size, "%s%d", base, n);
        bool taken = false;
        for (u32 i = 0; i < g_ed->count; ++i) taken = taken || SDL_strcmp(g_ed->anims[i].name, out) == 0;
        if (!taken) return;
    }
}

// ---- load / save

bool load_sheet(const char* path) {
    size_t size = 0;
    void*  text = SDL_LoadFile(path, &size);
    if (!text) return false;
    yyjson_doc* doc = yyjson_read(static_cast<const char*>(text), size, 0);
    SDL_free(text);
    if (!doc) {
        fprintf(stderr, "%s is not valid JSON\n", path);
        return false;
    }
    yyjson_val* root = yyjson_doc_get_root(doc);
    auto        num  = [&](yyjson_val* o, const char* k, f64 d) {
        yyjson_val* v = yyjson_obj_get(o, k);
        return v && yyjson_is_num(v) ? yyjson_get_num(v) : d;
    };
    if (yyjson_val* img = yyjson_obj_get(root, "image"); img && yyjson_is_str(img)) SDL_strlcpy(g_ed->image, yyjson_get_str(img), sizeof(g_ed->image));
    g_ed->fw      = static_cast<i32>(num(root, "frame_width", 16));
    g_ed->fh      = static_cast<i32>(num(root, "frame_height", 16));
    g_ed->margin  = static_cast<i32>(num(root, "margin", 0));
    g_ed->spacing = static_cast<i32>(num(root, "spacing", 0));
    if (yyjson_val* o = yyjson_obj_get(root, "origin"); o && yyjson_arr_size(o) == 2) {
        g_ed->ox = static_cast<f32>(yyjson_get_num(yyjson_arr_get(o, 0)));
        g_ed->oy = static_cast<f32>(yyjson_get_num(yyjson_arr_get(o, 1)));
    }
    size_t      i, max;
    yyjson_val* a;
    yyjson_arr_foreach(yyjson_obj_get(root, "animations"), i, max, a) {
        yyjson_val* name = yyjson_obj_get(a, "name");
        EditAnim*   e    = add_anim(name && yyjson_is_str(name) ? yyjson_get_str(name) : "anim");
        if (!e) break;
        e->fps  = static_cast<i32>(num(a, "fps", 10));
        yyjson_val* loop = yyjson_obj_get(a, "loop");
        for (int k = 0; k < 3; ++k) {
            if (loop && yyjson_is_str(loop) && SDL_strcmp(yyjson_get_str(loop), kLoops[k]) == 0) e->loop = k;
        }
        yyjson_val* frames = yyjson_obj_get(a, "frames");
        yyjson_val* durs   = yyjson_obj_get(a, "durations");
        size_t      k, kmax;
        yyjson_val* f;
        yyjson_arr_foreach(frames, k, kmax, f) {
            if (e->count >= kMaxFrames) break;
            e->frames[e->count] = static_cast<u16>(yyjson_get_num(f));
            yyjson_val* d       = durs ? yyjson_arr_get(durs, k) : nullptr;
            e->durations[e->count++] = d ? static_cast<u16>(yyjson_get_num(d)) : static_cast<u16>(1000 / SDL_max(1, e->fps));
        }
        e->custom = durs != nullptr;
    }
    yyjson_doc_free(doc);
    g_ed->selected = g_ed->count ? 0 : -1;
    g_ed->dirty    = false;
    return true;
}

void append(Array<char>& out, const char* text) {
    const u32 n = static_cast<u32>(SDL_strlen(text));
    SDL_memcpy(out.push_n(n), text, n);
}

void append_string(Array<char>& out, const char* text) {  // a JSON string literal
    out.push('"');
    for (const char* c = text; *c; ++c) {
        if (*c == '"' || *c == '\\') out.push('\\');
        if (static_cast<unsigned char>(*c) >= 0x20) out.push(*c);
    }
    out.push('"');
}

bool save() {
    Array<char> out;
    char        line[256];
    append(out, "{\n  \"image\": ");
    append_string(out, g_ed->image);
    SDL_snprintf(line, sizeof(line), ",\n  \"frame_width\": %d, \"frame_height\": %d, \"margin\": %d, \"spacing\": %d,\n  \"origin\": [%g, %g],\n  \"animations\": [",
                 g_ed->fw, g_ed->fh, g_ed->margin, g_ed->spacing, static_cast<f64>(g_ed->ox), static_cast<f64>(g_ed->oy));
    append(out, line);
    for (u32 i = 0; i < g_ed->count; ++i) {
        const EditAnim& a = g_ed->anims[i];
        append(out, i ? ",\n    { \"name\": " : "\n    { \"name\": ");
        append_string(out, a.name);
        append(out, ", \"frames\": [");
        for (u32 k = 0; k < a.count; ++k) {
            SDL_snprintf(line, sizeof(line), "%s%u", k ? ", " : "", a.frames[k]);
            append(out, line);
        }
        append(out, "]");
        if (a.custom) {
            append(out, ", \"durations\": [");
            for (u32 k = 0; k < a.count; ++k) {
                SDL_snprintf(line, sizeof(line), "%s%u", k ? ", " : "", a.durations[k]);
                append(out, line);
            }
            append(out, "]");
        }
        SDL_snprintf(line, sizeof(line), ", \"fps\": %d, \"loop\": \"%s\" }", a.fps, kLoops[a.loop]);
        append(out, line);
    }
    append(out, "\n  ]\n}\n");
    if (!SDL_SaveFile(g_ed->sheet_path, out.data(), out.size())) {
        char msg[300];
        SDL_snprintf(msg, sizeof(msg), "Can't save: %s", SDL_GetError());
        set_status(msg);
        return false;
    }
    g_ed->dirty = false;
    set_status("Saved");
    return true;
}

// ---- UI

// The current preview frame (sheet frame index), from the animation's timing.
i32 preview_frame(const EditAnim& a) {
    if (a.count == 0) return -1;
    // the step list, ping-pong expanded: 0 1 2 3 2 1
    u32 steps[kMaxFrames * 2], n = 0;
    for (u32 i = 0; i < a.count; ++i) steps[n++] = i;
    if (a.loop == 2 && a.count > 2) {
        for (u32 i = a.count - 2; i >= 1; --i) steps[n++] = i;
    }
    f32 total = 0;
    for (u32 i = 0; i < n; ++i) total += a.custom ? a.durations[steps[i]] / 1000.0f : 1.0f / static_cast<f32>(SDL_max(1, a.fps));
    f32 t = g_ed->preview_time;
    if (a.loop == 1) t = SDL_min(t, total - 0.0001f);
    else if (total > 0) t = SDL_fmodf(t, total);
    for (u32 i = 0; i < n; ++i) {
        const f32 d = a.custom ? a.durations[steps[i]] / 1000.0f : 1.0f / static_cast<f32>(SDL_max(1, a.fps));
        if (t < d) return a.frames[steps[i]];
        t -= d;
    }
    return a.frames[steps[n - 1]];
}

void sheet_view() {
    ImGui::SetNextItemWidth(220);
    ImGui::SliderFloat("Zoom", &g_ed->zoom, 1.0f, 12.0f, "%.0fx");
    ImGui::SameLine();
    ImGui::TextDisabled("Click a frame to add it to the animation (Shift: a range)");
    ImGui::BeginChild("sheet", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const f32    z      = g_ed->zoom;
    ImGui::Image(devui::texture_id(g_ed->texture), ImVec2(static_cast<f32>(g_ed->tex_w) * z, static_cast<f32>(g_ed->tex_h) * z));
    ImDrawList* dl   = ImGui::GetWindowDrawList();
    const i32   cols = columns(), rws = rows();
    // the grid
    for (i32 f = 0; f < cols * rws; ++f) {
        f32 x, y;
        frame_rect(f, x, y);
        const ImVec2 a = {origin.x + x * z, origin.y + y * z}, b = {a.x + static_cast<f32>(g_ed->fw) * z, a.y + static_cast<f32>(g_ed->fh) * z};
        dl->AddRect(a, b, IM_COL32(255, 255, 255, 50));
    }
    // frames of the selected animation, with their order
    if (EditAnim* cur = current()) {
        for (u32 i = 0; i < cur->count; ++i) {
            f32 x, y;
            frame_rect(cur->frames[i], x, y);
            const ImVec2 a = {origin.x + x * z, origin.y + y * z}, b = {a.x + static_cast<f32>(g_ed->fw) * z, a.y + static_cast<f32>(g_ed->fh) * z};
            dl->AddRectFilled(a, b, IM_COL32(80, 160, 255, 50));
            dl->AddRect(a, b, IM_COL32(80, 160, 255, 255), 0.0f, 2.0f);
            char num[8];
            SDL_snprintf(num, sizeof(num), "%u", i + 1);
            dl->AddText({a.x + 3 + static_cast<f32>(i % 3) * 0, a.y + 2 + static_cast<f32>(i / 64) * 12}, IM_COL32(255, 255, 255, 255), num);
        }
    }
    // hover and click
    if (ImGui::IsItemHovered() && cols > 0) {
        const ImVec2 m  = ImGui::GetMousePos();
        const i32    px = static_cast<i32>((m.x - origin.x) / z) - g_ed->margin;
        const i32    py = static_cast<i32>((m.y - origin.y) / z) - g_ed->margin;
        const i32    c  = px / (g_ed->fw + g_ed->spacing), r = py / (g_ed->fh + g_ed->spacing);
        if (px >= 0 && py >= 0 && c < cols && r < rws) {
            const i32 f = r * cols + c;
            f32       x, y;
            frame_rect(f, x, y);
            const ImVec2 a = {origin.x + x * z, origin.y + y * z}, b = {a.x + static_cast<f32>(g_ed->fw) * z, a.y + static_cast<f32>(g_ed->fh) * z};
            dl->AddRect(a, b, IM_COL32(255, 220, 80, 255), 0.0f, 2.0f);
            ImGui::SetTooltip("frame %d", f);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                EditAnim* cur = current();
                if (!cur) {
                    char name[48];
                    unique_name("idle", name, sizeof(name));
                    cur = add_anim(name);
                }
                if (cur) {
                    const bool range = ImGui::GetIO().KeyShift && g_ed->last_clicked >= 0;
                    const i32  from  = range ? g_ed->last_clicked + (f >= g_ed->last_clicked ? 1 : -1) : f;
                    const i32  step  = f >= from ? 1 : -1;
                    for (i32 k = from;; k += step) {
                        if (cur->count < kMaxFrames) {
                            cur->durations[cur->count] = static_cast<u16>(1000 / SDL_max(1, cur->fps));
                            cur->frames[cur->count++]  = static_cast<u16>(k);
                        }
                        if (k == f) break;
                    }
                    g_ed->last_clicked = f;
                    g_ed->dirty        = true;
                }
            }
        }
    }
    ImGui::EndChild();
}

void grid_panel() {
    ImGui::SeparatorText("Frame grid");
    bool changed = false;
    ImGui::PushItemWidth(110);
    changed |= ImGui::InputInt("Width", &g_ed->fw);
    ImGui::SameLine();
    changed |= ImGui::InputInt("Height", &g_ed->fh);
    changed |= ImGui::InputInt("Margin", &g_ed->margin);
    ImGui::SameLine();
    changed |= ImGui::InputInt("Spacing", &g_ed->spacing);
    ImGui::PopItemWidth();
    g_ed->fw      = SDL_clamp(g_ed->fw, 1, SDL_max(1, g_ed->tex_w));
    g_ed->fh      = SDL_clamp(g_ed->fh, 1, SDL_max(1, g_ed->tex_h));
    g_ed->margin  = SDL_max(0, g_ed->margin);
    g_ed->spacing = SDL_max(0, g_ed->spacing);
    ImGui::TextDisabled("%d x %d frames in a %d x %d image", columns(), rows(), g_ed->tex_w, g_ed->tex_h);
    g_ed->dirty |= changed;

    ImGui::SeparatorText("Origin (the point placed at x, y)");
    if (ImGui::SliderFloat2("##origin", &g_ed->ox, 0.0f, 1.0f, "%.2f")) g_ed->dirty = true;
    if (ImGui::SmallButton("Top-left")) { g_ed->ox = 0; g_ed->oy = 0; g_ed->dirty = true; }
    ImGui::SameLine();
    if (ImGui::SmallButton("Center")) { g_ed->ox = 0.5f; g_ed->oy = 0.5f; g_ed->dirty = true; }
    ImGui::SameLine();
    if (ImGui::SmallButton("Feet (bottom-center)")) { g_ed->ox = 0.5f; g_ed->oy = 1.0f; g_ed->dirty = true; }
}

void animations_panel() {
    ImGui::SeparatorText("Animations");
    if (ImGui::BeginListBox("##anims", ImVec2(-1, 6 * ImGui::GetTextLineHeightWithSpacing()))) {
        for (u32 i = 0; i < g_ed->count; ++i) {
            char label[80];
            SDL_snprintf(label, sizeof(label), "%s  (%u frames)##%u", g_ed->anims[i].name, g_ed->anims[i].count, i);
            if (ImGui::Selectable(label, g_ed->selected == static_cast<i32>(i))) {
                g_ed->selected     = static_cast<i32>(i);
                g_ed->preview_time = 0;
            }
        }
        ImGui::EndListBox();
    }
    if (ImGui::Button("New")) {
        char name[48];
        unique_name("anim", name, sizeof(name));
        add_anim(name);
    }
    ImGui::SameLine();
    EditAnim* cur = current();
    ImGui::BeginDisabled(!cur);
    if (ImGui::Button("Duplicate") && cur && g_ed->count < kMaxAnims) {
        const EditAnim copy = *cur;
        char           name[48];
        unique_name(copy.name, name, sizeof(name));
        EditAnim* dup = add_anim(name);
        if (dup) {
            const u32 n = dup->count;
            *dup        = copy;
            SDL_strlcpy(dup->name, name, sizeof(dup->name));
            (void)n;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete") && cur) {
        for (u32 i = static_cast<u32>(g_ed->selected); i + 1 < g_ed->count; ++i) g_ed->anims[i] = g_ed->anims[i + 1];
        --g_ed->count;
        g_ed->selected = g_ed->count ? SDL_min(g_ed->selected, static_cast<i32>(g_ed->count) - 1) : -1;
        g_ed->dirty    = true;
    }
    ImGui::EndDisabled();

    cur = current();
    if (!cur) {
        ImGui::TextWrapped("Click frames on the sheet to start an animation.");
        return;
    }
    ImGui::SeparatorText("Selected");
    if (ImGui::InputText("Name", cur->name, sizeof(cur->name))) g_ed->dirty = true;
    if (ImGui::SliderInt("Speed (fps)", &cur->fps, 1, 60)) {
        g_ed->dirty = true;
        if (!cur->custom) {
            for (u32 i = 0; i < cur->count; ++i) cur->durations[i] = static_cast<u16>(1000 / cur->fps);
        }
    }
    if (ImGui::Combo("Looping", &cur->loop, "loop\0once\0ping-pong\0")) g_ed->dirty = true;
    if (ImGui::Checkbox("Own duration per frame", &cur->custom)) g_ed->dirty = true;

    ImGui::TextDisabled("Frames: drag to reorder, right-click to remove");
    const f32 thumb = 40.0f;
    i32       remove = -1;
    for (u32 i = 0; i < cur->count; ++i) {
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginGroup();
        f32 x, y;
        frame_rect(cur->frames[i], x, y);
        ImGui::ImageButton("f", devui::texture_id(g_ed->texture), ImVec2(thumb, thumb * static_cast<f32>(g_ed->fh) / static_cast<f32>(g_ed->fw)),
                           uv(x, y), uv(x + static_cast<f32>(g_ed->fw), y + static_cast<f32>(g_ed->fh)));
        if (ImGui::BeginDragDropSource()) {
            const int from = static_cast<int>(i);
            ImGui::SetDragDropPayload("frame", &from, sizeof(from));
            ImGui::Text("frame %u", cur->frames[i]);
            ImGui::EndDragDropSource();
        }
        if (ImGui::BeginDragDropTarget()) {
            if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("frame")) {
                const u32 from = static_cast<u32>(*static_cast<const int*>(p->Data));
                const u16 f = cur->frames[from], d = cur->durations[from];
                if (from < i) {
                    for (u32 k = from; k < i; ++k) { cur->frames[k] = cur->frames[k + 1]; cur->durations[k] = cur->durations[k + 1]; }
                } else {
                    for (u32 k = from; k > i; --k) { cur->frames[k] = cur->frames[k - 1]; cur->durations[k] = cur->durations[k - 1]; }
                }
                cur->frames[i]    = f;
                cur->durations[i] = d;
                g_ed->dirty       = true;
            }
            ImGui::EndDragDropTarget();
        }
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) remove = static_cast<i32>(i);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("frame %u", cur->frames[i]);
        if (cur->custom) {
            int ms = cur->durations[i];
            ImGui::SetNextItemWidth(thumb + 8);
            if (ImGui::DragInt("##ms", &ms, 1, 1, 5000, "%dms")) {
                cur->durations[i] = static_cast<u16>(ms);
                g_ed->dirty       = true;
            }
        }
        ImGui::EndGroup();
        ImGui::PopID();
        if ((i + 1) % 6 != 0) ImGui::SameLine();
    }
    ImGui::NewLine();
    if (remove >= 0) {
        for (u32 k = static_cast<u32>(remove); k + 1 < cur->count; ++k) {
            cur->frames[k]    = cur->frames[k + 1];
            cur->durations[k] = cur->durations[k + 1];
        }
        --cur->count;
        g_ed->dirty = true;
    }
    if (cur->count && ImGui::SmallButton("Clear frames")) {
        cur->count  = 0;
        g_ed->dirty = true;
    }
}

void preview_panel() {
    ImGui::SeparatorText("Preview");
    EditAnim* cur = current();
    if (ImGui::Button(g_ed->playing ? "Pause" : "Play")) g_ed->playing = !g_ed->playing;
    ImGui::SameLine();
    if (ImGui::Button("Restart")) g_ed->preview_time = 0;
    ImGui::SameLine();
    ImGui::Checkbox("Flip", &g_ed->flip);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##pzoom", &g_ed->preview_zoom, 1.0f, 16.0f, "zoom %.0fx");
    const i32 frame = cur ? preview_frame(*cur) : -1;
    const f32 w = static_cast<f32>(g_ed->fw) * g_ed->preview_zoom, h = static_cast<f32>(g_ed->fh) * g_ed->preview_zoom;
    const ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList*  dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, {at.x + w, at.y + h}, IM_COL32(60, 64, 80, 255));
    if (frame >= 0) {
        f32 x, y;
        frame_rect(frame, x, y);
        ImVec2 uv0 = uv(x, y), uv1 = uv(x + static_cast<f32>(g_ed->fw), y + static_cast<f32>(g_ed->fh));
        if (g_ed->flip) {
            const f32 t = uv0.x;
            uv0.x       = uv1.x;
            uv1.x       = t;
        }
        dl->AddImage(devui::texture_id(g_ed->texture), at, {at.x + w, at.y + h}, uv0, uv1);
    }
    // the origin
    const ImVec2 o = {at.x + g_ed->ox * w, at.y + g_ed->oy * h};
    dl->AddLine({o.x - 8, o.y}, {o.x + 8, o.y}, IM_COL32(255, 80, 80, 255), 2);
    dl->AddLine({o.x, o.y - 8}, {o.x, o.y + 8}, IM_COL32(255, 80, 80, 255), 2);
    ImGui::Dummy(ImVec2(w, h));
    if (cur && frame >= 0) ImGui::TextDisabled("frame %d", frame);
}

void on_update(void*, f32 dt) {
    Editor& e = *g_ed;
    if (e.save_and_quit) {
        nether::request_quit(!save());
        e.save_and_quit = false;
    }
    if (e.playing) e.preview_time += dt;
    devui::new_frame();

    const ImGuiIO& io = ImGui::GetIO();
    if ((io.KeyCtrl || io.KeySuper) && ImGui::IsKeyPressed(ImGuiKey_S)) save();
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Space)) e.playing = !e.playing;

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::Begin("animate", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar);
    if (ImGui::BeginMenuBar()) {
        if (ImGui::MenuItem("Save", "Ctrl+S")) save();
        ImGui::TextDisabled("|  %s%s", e.sheet_path, e.dirty ? "  (unsaved)" : "");
        if (e.status[0] && nether::time_seconds() < e.status_until) {
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.5f, 1, 0.6f, 1), "  %s", e.status);
        }
        ImGui::EndMenuBar();
    }
    const f32 panel = 420.0f;
    ImGui::BeginChild("left", ImVec2(ImGui::GetContentRegionAvail().x - panel, 0));
    sheet_view();
    ImGui::EndChild();
    ImGui::SameLine();
    ImGui::BeginChild("right", ImVec2(0, 0));
    grid_panel();
    animations_panel();
    preview_panel();
    ImGui::EndChild();
    ImGui::End();

    if (e.dirty != e.was_dirty) {
        char title[300];
        const char* name = SDL_strrchr(e.sheet_path, '/');
        SDL_snprintf(title, sizeof(title), "%s%s - NETHER animate", name ? name + 1 : e.sheet_path, e.dirty ? " *" : "");
        nether::set_window_title(title);
        e.was_dirty = e.dirty;
    }
}

// --snapshot: the UI of one frame drawn into a texture, saved as a PPM image.
void write_snapshot() {
    Array<u8> pixels;
    gfx::download_texture(g_ed->snapshot_target, pixels);
    const u32   w = gfx::texture_width(g_ed->snapshot_target), h = gfx::texture_height(g_ed->snapshot_target);
    Array<u8>   out;
    char        header[64];
    const int   n = SDL_snprintf(header, sizeof(header), "P6\n%u %u\n255\n", w, h);
    SDL_memcpy(out.push_n(static_cast<u32>(n)), header, static_cast<usize>(n));
    for (u32 i = 0; i + 3 < pixels.size(); i += 4) {
        u8* p = out.push_n(3);
        p[0]  = pixels[i];
        p[1]  = pixels[i + 1];
        p[2]  = pixels[i + 2];
    }
    SDL_SaveFile(g_ed->snapshot, out.data(), out.size());
}

void on_render(void*, gfx::Frame& frame) {
    const u64 n = nether::frame_index() + 1;
    if (g_ed->snapshot[0] && g_ed->frames_limit && n == g_ed->frames_limit - 1) {
        g_ed->snapshot_target = gfx::create_texture({.width = frame.width, .height = frame.height, .render_target = true});
        draw::begin(frame, {.target = g_ed->snapshot_target, .clear = true, .clear_color = gfx::rgba(0x15161cff)});
        draw::end();
        devui::render_to(frame, g_ed->snapshot_target);
        return;
    }
    if (g_ed->snapshot_target.id && n >= g_ed->frames_limit) write_snapshot();
    draw::begin(frame, {.clear = true, .clear_color = gfx::rgba(0x15161cff)});
    draw::end();
    devui::render(frame);
    if (g_ed->frames_limit && n >= g_ed->frames_limit) nether::request_quit();
}

void on_event(void*, const SDL_Event& event) { devui::process_event(event); }

bool on_init(void*) {
    if (!devui::init(nether::window())) return false;
    // the image is relative to the sheet ("../art/hero.png" too: the editor isn't a game,
    // so it may reach outside a folder): load it from its own folder
    char path[1300], folder[1300];
    SDL_snprintf(path, sizeof(path), "%s%s", g_ed->sheet_dir, g_ed->image);
    SDL_strlcpy(folder, path, sizeof(folder));
    char*       slash = SDL_strrchr(folder, '/');
    const char* name  = slash ? SDL_strrchr(path, '/') + 1 : path;
    if (slash) slash[1] = '\0';
    else SDL_strlcpy(folder, "./", sizeof(folder));
    fs::set_asset_root(folder);
    g_ed->texture = gfx::load_texture(name, gfx::Filter::Nearest);
    if (!g_ed->texture.id) {
        fprintf(stderr, "cannot load the image '%s'\n", path);
        devui::shutdown();  // the app skips shutdown when init fails
        return false;
    }
    g_ed->tex_w = static_cast<i32>(gfx::texture_width(g_ed->texture));
    g_ed->tex_h = static_cast<i32>(gfx::texture_height(g_ed->texture));
    if (g_ed->count == 0) {  // a new sheet: guess the grid. A one-row strip of squares, else 16 px
        if (g_ed->tex_w > g_ed->tex_h && g_ed->tex_w % g_ed->tex_h == 0 && g_ed->tex_h <= 128) {
            g_ed->fw = g_ed->fh = g_ed->tex_h;
        } else {
            g_ed->fw = g_ed->fh = SDL_min(16, SDL_min(g_ed->tex_w, g_ed->tex_h));
        }
    }
    g_ed->zoom         = SDL_clamp(800.0f / static_cast<f32>(SDL_max(g_ed->tex_w, g_ed->tex_h)), 1.0f, 8.0f);
    g_ed->zoom         = SDL_floorf(g_ed->zoom);
    g_ed->preview_zoom = SDL_clamp(SDL_floorf(140.0f / static_cast<f32>(SDL_max(g_ed->fw, g_ed->fh))), 1.0f, 16.0f);
    return true;
}

void on_shutdown(void*) {
    if (g_ed->dirty && g_ed->count > 0) {
        if (save()) printf("Saved %s\n", g_ed->sheet_path);
    }
    gfx::destroy_texture(g_ed->texture);
    gfx::destroy_texture(g_ed->snapshot_target);
    devui::shutdown();
    SDL_free(g_ed);
    g_ed = nullptr;
}

bool ends_with(const char* s, const char* suffix) {
    const usize a = SDL_strlen(s), b = SDL_strlen(suffix);
    return a >= b && SDL_strcasecmp(s + a - b, suffix) == 0;
}

}  // namespace

bool animate_config(int argc, char** argv, AppConfig& cfg) {
    if (argc < 3) {
        fprintf(stderr, "usage: nether animate <image.png | sheet.anim.json>\n");
        cfg.exit_code = 1;
        return true;
    }
    g_ed  = static_cast<Editor*>(SDL_calloc(1, sizeof(Editor)));
    *g_ed = Editor();
    const char* arg = argv[2];
    char        dir[1024];
    SDL_strlcpy(dir, arg, sizeof(dir));
    char* slash = SDL_strrchr(dir, '/');
    const char* file = slash ? slash + 1 : arg;
    if (slash) slash[1] = '\0';
    else SDL_strlcpy(dir, "./", sizeof(dir));

    if (ends_with(arg, ".anim.json")) {
        SDL_strlcpy(g_ed->sheet_path, arg, sizeof(g_ed->sheet_path));
        if (!load_sheet(arg)) {
            fprintf(stderr, "cannot read %s\n", arg);
            cfg.exit_code = 1;
            return true;
        }
    } else {
        // an image: its sheet is next to it, same name + .anim.json (loaded if it exists)
        SDL_strlcpy(g_ed->image, file, sizeof(g_ed->image));
        char base[1024];
        SDL_strlcpy(base, arg, sizeof(base));
        char* dot = SDL_strrchr(base, '.');
        if (dot && (!SDL_strrchr(base, '/') || dot > SDL_strrchr(base, '/'))) *dot = '\0';
        SDL_snprintf(g_ed->sheet_path, sizeof(g_ed->sheet_path), "%s.anim.json", base);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(g_ed->sheet_path, &info) && info.type == SDL_PATHTYPE_FILE) {
            load_sheet(g_ed->sheet_path);
            SDL_strlcpy(g_ed->image, file, sizeof(g_ed->image));  // the image given wins
        }
    }
    SDL_strlcpy(g_ed->sheet_dir, dir, sizeof(g_ed->sheet_dir));
    for (int i = 3; i + 1 < argc; ++i) {
        if (SDL_strcmp(argv[i], "--frames") == 0) g_ed->frames_limit = SDL_strtoull(argv[i + 1], nullptr, 10);
        if (SDL_strcmp(argv[i], "--snapshot") == 0) SDL_strlcpy(g_ed->snapshot, argv[i + 1], sizeof(g_ed->snapshot));
    }
    for (int i = 3; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--save") == 0) g_ed->save_and_quit = true;
    }

    cfg.title     = "NETHER animate";
    cfg.width     = 1280;
    cfg.height    = 800;
    cfg.resizable = true;
    cfg.init      = on_init;
    cfg.update    = on_update;
    cfg.render    = on_render;
    cfg.event     = on_event;
    cfg.shutdown  = on_shutdown;
    return true;
}
