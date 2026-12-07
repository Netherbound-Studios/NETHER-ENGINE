// 2D batch renderer. Geometry for a whole pass is collected on the CPU, then
// end() uploads it in one copy pass and replays it as a few draw calls, one per
// run of (texture, sampler, transform).

#include "effect_internal.h"
#include "gfx_internal.h"

#include "nether/app.h"
#include "nether/core/log.h"
#include "nether/gfx/draw.h"
#include "nether/gfx/shader.h"

// Generated from engine/shaders/*.hlsl by nether_add_shaders().
#include "sprite_frag.h"
#include "sprite_vert.h"

namespace nether::draw {
namespace {

struct Vertex {
    f32 x, y;
    f32 u, v;
    u32 color;  // RGBA8, bytes in r,g,b,a order
};
static_assert(sizeof(Vertex) == 20);

struct Batch {
    SDL_GPUTexture* texture;
    SDL_GPUSampler* sampler;
    u32             matrix;  // index into State::matrices
    Blend           blend;
    u32             effect;  // gfx::Effect id, 0 = default shader
    u32             params;  // index into State::params (effects only)
    u32             first_index;
    u32             index_count;
};

struct PipelineEntry {
    SDL_GPUTextureFormat     format;
    Blend                    blend;
    u32                      effect;
    SDL_GPUGraphicsPipeline* pipeline;
};

// An effect's fragment uniforms (effect.cpp's cbuffer NetherEffect).
struct EffectUniforms {
    f32 params[16];
    f32 time;
    f32 pad0[3];
    f32 resolution[2];
    f32 pad1[2];
};
static_assert(sizeof(EffectUniforms) == 96);

struct EffectParams {
    f32 v[16];
};

constexpr i32 kMaxPipelines      = 64;  // target formats x blend modes x effects
constexpr u32 kInitialBufferSize = 64 * 1024;

struct State {
    Camera2D camera;             // the latest set_camera (valid while has_camera)
    bool     has_camera = false;  // false: screen space
    SDL_GPUShader* vs = nullptr;
    SDL_GPUShader* fs = nullptr;

    PipelineEntry pipelines[kMaxPipelines] = {};
    i32           pipeline_count           = 0;

    SDL_GPUBuffer*         vbuf      = nullptr;
    u32                    vbuf_size = 0;
    SDL_GPUBuffer*         ibuf      = nullptr;
    u32                    ibuf_size = 0;
    SDL_GPUTransferBuffer* tbuf      = nullptr;
    u32                    tbuf_size = 0;

    Array<Vertex> vertices;
    Array<u32>    indices;
    Array<Batch>  batches;
    Array<Mat4>   matrices;
    Array<EffectParams> params;

    bool                  in_pass     = false;
    SDL_GPUCommandBuffer* cmd         = nullptr;
    SDL_GPUTexture*       target      = nullptr;
    SDL_GPUTextureFormat  format      = SDL_GPU_TEXTUREFORMAT_INVALID;
    u32                   width       = 0;
    u32                   height      = 0;
    bool                  clear       = false;
    gfx::Color            clear_color = {};
    Blend                 blend       = Blend::Alpha;
    u32                   effect      = 0;

    Stats stats;
};

State g;

u32 pack_color(gfx::Color c) {
    auto byte = [](f32 v) { return static_cast<u32>(clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return byte(c.r) | (byte(c.g) << 8) | (byte(c.b) << 16) | (byte(c.a) << 24);
}

SDL_GPUGraphicsPipeline* get_pipeline(SDL_GPUTextureFormat format, Blend blend, u32 effect) {
    for (i32 i = 0; i < g.pipeline_count; ++i) {
        const PipelineEntry& e = g.pipelines[i];
        if (e.format == format && e.blend == blend && e.effect == effect) return e.pipeline;
    }
    if (g.pipeline_count >= kMaxPipelines) {
        NETHER_ERROR("draw: too many pipelines");
        return nullptr;
    }

    SDL_GPUColorTargetDescription target       = {};
    target.format                              = format;
    SDL_GPUColorTargetBlendState& bs = target.blend_state;
    bs.color_blend_op                = SDL_GPU_BLENDOP_ADD;
    bs.alpha_blend_op                = SDL_GPU_BLENDOP_ADD;
    switch (blend) {
        case Blend::Alpha:  // straight alpha; dst alpha accumulates coverage
            bs.enable_blend          = true;
            bs.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            bs.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            bs.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            bs.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            break;
        case Blend::Additive:  // light: color * alpha added, destination alpha kept
            bs.enable_blend          = true;
            bs.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
            bs.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            bs.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            bs.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            break;
        case Blend::Multiply:  // darken: destination * color
            bs.enable_blend          = true;
            bs.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
            bs.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            bs.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            bs.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            break;
        case Blend::Opaque:  // overwrite, alpha included (copying render targets)
            bs.enable_blend = false;
            break;
    }

    SDL_GPUVertexBufferDescription buffer = {};
    buffer.slot                           = 0;
    buffer.pitch                          = sizeof(Vertex);
    buffer.input_rate                     = SDL_GPU_VERTEXINPUTRATE_VERTEX;

    SDL_GPUVertexAttribute attributes[3] = {};
    attributes[0]                        = {0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, x)};
    attributes[1]                        = {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, offsetof(Vertex, u)};
    attributes[2]                        = {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, offsetof(Vertex, color)};

    SDL_GPUGraphicsPipelineCreateInfo info                = {};
    SDL_GPUShader* vs = g.vs;
    SDL_GPUShader* fs = g.fs;
    if (effect != 0) {
        SDL_GPUShader* effect_vs = nullptr;
        if (!gfx::detail::effect_shaders({effect}, effect_vs, fs)) return nullptr;
        if (effect_vs) vs = effect_vs;
    }
    info.vertex_shader                                    = vs;
    info.fragment_shader                                  = fs;
    info.vertex_input_state.vertex_buffer_descriptions    = &buffer;
    info.vertex_input_state.num_vertex_buffers            = 1;
    info.vertex_input_state.vertex_attributes             = attributes;
    info.vertex_input_state.num_vertex_attributes         = 3;
    info.primitive_type                                   = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode                       = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode                       = SDL_GPU_CULLMODE_NONE;
    info.target_info.color_target_descriptions            = &target;
    info.target_info.num_color_targets                    = 1;

    SDL_GPUGraphicsPipeline* pipeline = SDL_CreateGPUGraphicsPipeline(gfx::device(), &info);
    if (!pipeline) {
        NETHER_ERROR("SDL_CreateGPUGraphicsPipeline failed: %s", SDL_GetError());
        return nullptr;
    }
    g.pipelines[g.pipeline_count++] = {format, blend, effect, pipeline};
    return pipeline;
}

u32 grown_size(u32 current, u32 needed) {
    u32 size = current ? current : kInitialBufferSize;
    while (size < needed) size *= 2;
    return size;
}

bool ensure_gpu_buffer(SDL_GPUBuffer*& buffer, u32& size, u32 needed, SDL_GPUBufferUsageFlags usage) {
    if (buffer && needed <= size) return true;
    if (buffer) SDL_ReleaseGPUBuffer(gfx::device(), buffer);  // deferred until the GPU is done
    SDL_GPUBufferCreateInfo info = {};
    info.usage                   = usage;
    info.size                    = grown_size(size, needed);
    buffer                       = SDL_CreateGPUBuffer(gfx::device(), &info);
    size                         = buffer ? info.size : 0;
    if (!buffer) NETHER_ERROR("SDL_CreateGPUBuffer failed: %s", SDL_GetError());
    return buffer != nullptr;
}

bool ensure_transfer_buffer(u32 needed) {
    if (g.tbuf && needed <= g.tbuf_size) return true;
    if (g.tbuf) SDL_ReleaseGPUTransferBuffer(gfx::device(), g.tbuf);
    SDL_GPUTransferBufferCreateInfo info = {};
    info.usage                           = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size                            = grown_size(g.tbuf_size, needed);
    g.tbuf                               = SDL_CreateGPUTransferBuffer(gfx::device(), &info);
    g.tbuf_size                          = g.tbuf ? info.size : 0;
    if (!g.tbuf) NETHER_ERROR("SDL_CreateGPUTransferBuffer failed: %s", SDL_GetError());
    return g.tbuf != nullptr;
}

bool upload_geometry() {
    const u32 vbytes = static_cast<u32>(g.vertices.size_bytes());
    const u32 ibytes = static_cast<u32>(g.indices.size_bytes());
    if (!ensure_gpu_buffer(g.vbuf, g.vbuf_size, vbytes, SDL_GPU_BUFFERUSAGE_VERTEX) ||
        !ensure_gpu_buffer(g.ibuf, g.ibuf_size, ibytes, SDL_GPU_BUFFERUSAGE_INDEX) ||
        !ensure_transfer_buffer(vbytes + ibytes)) {
        return false;
    }

    // cycle = true: if an earlier pass this frame still uses these buffers, SDL
    // hands us fresh memory instead of overwriting data in flight.
    auto* mapped = static_cast<u8*>(SDL_MapGPUTransferBuffer(gfx::device(), g.tbuf, true));
    if (!mapped) {
        NETHER_ERROR("SDL_MapGPUTransferBuffer failed: %s", SDL_GetError());
        return false;
    }
    SDL_memcpy(mapped, g.vertices.data(), vbytes);
    SDL_memcpy(mapped + vbytes, g.indices.data(), ibytes);
    SDL_UnmapGPUTransferBuffer(gfx::device(), g.tbuf);

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(g.cmd);
    SDL_GPUTransferBufferLocation src = {g.tbuf, 0};
    SDL_GPUBufferRegion           dst = {g.vbuf, 0, vbytes};
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    src.offset = vbytes;
    dst        = {g.ibuf, 0, ibytes};
    SDL_UploadToGPUBuffer(copy, &src, &dst, true);
    SDL_EndGPUCopyPass(copy);
    return true;
}

// Selects the texture/sampler for the next geometry, starting a new batch if needed.
void use_texture(SDL_GPUTexture* texture, SDL_GPUSampler* sampler) {
    const u32 matrix = g.matrices.size() - 1;
    const u32 params = g.params.empty() ? 0 : g.params.size() - 1;
    if (!g.batches.empty()) {
        Batch& last = g.batches.back();
        if (last.texture == texture && last.sampler == sampler && last.matrix == matrix && last.blend == g.blend &&
            last.effect == g.effect && (g.effect == 0 || last.params == params)) {
            return;
        }
        if (last.index_count == 0) {  // nothing drawn with it yet: just retarget
            last.texture = texture;
            last.sampler = sampler;
            last.matrix  = matrix;
            last.blend   = g.blend;
            last.effect  = g.effect;
            last.params  = params;
            return;
        }
    }
    g.batches.push({texture, sampler, matrix, g.blend, g.effect, params, g.indices.size(), 0});
}

bool use_white() {
    const gfx::Texture white = gfx::white_texture();
    SDL_GPUTexture*    tex   = gfx::detail::texture_gpu(white);
    if (!tex) return false;
    use_texture(tex, gfx::detail::texture_sampler(white));
    return true;
}

void push_quad(const Vec2 p[4], const Vec2 uv[4], u32 color) {
    const u32 base = g.vertices.size();
    Vertex*   v    = g.vertices.push_n(4);
    for (int i = 0; i < 4; ++i) v[i] = {p[i].x, p[i].y, uv[i].x, uv[i].y, color};
    u32* idx = g.indices.push_n(6);
    idx[0]   = base;
    idx[1]   = base + 1;
    idx[2]   = base + 2;
    idx[3]   = base;
    idx[4]   = base + 2;
    idx[5]   = base + 3;
    g.batches.back().index_count += 6;
}

void push_solid_quad(const Vec2 p[4], gfx::Color color) {
    if (!g.in_pass || !use_white()) return;
    const Vec2 uv[4] = {{0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, 0.5f}};
    push_quad(p, uv, pack_color(color));
}

void push_matrix(const Mat4& m) { g.matrices.push(m); }

// The camera's view transform, without projection: world -> pixels relative to target center.
Mat4 camera_view(const Camera2D& c) {
    return scale({c.zoom, c.zoom}) * rotate_z(-c.rotation) * translate(-c.position);
}

}  // namespace

void begin(gfx::Frame& frame, const Pass& pass) {
    if (g.in_pass) {
        NETHER_WARN("draw::begin called without draw::end");
        end();
    }
    g.in_pass = true;
    g.cmd     = frame.cmd;
    g.target  = nullptr;

    if (pass.target.id != 0) {
        if (gfx::detail::texture_is_render_target(pass.target)) {
            g.target = gfx::detail::texture_gpu(pass.target);
            g.format = gfx::detail::kTextureFormat;
            g.width  = gfx::texture_width(pass.target);
            g.height = gfx::texture_height(pass.target);
        } else {
            NETHER_WARN("draw::begin: target is not a valid render-target texture");
        }
    } else {
        g.target = frame.target;
        g.format = gfx::detail::swapchain_format();
        g.width  = frame.width;
        g.height = frame.height;
    }

    g.clear       = pass.clear;
    g.clear_color = pass.clear_color;
    g.vertices.clear();
    g.indices.clear();
    g.batches.clear();
    g.matrices.clear();
    g.params.clear();
    g.blend  = Blend::Alpha;
    g.effect = 0;
    set_screen_space();
}

void end() {
    if (!g.in_pass) {
        NETHER_WARN("draw::end called without draw::begin");
        return;
    }
    g.in_pass = false;
    g.stats   = {0, g.vertices.size(), g.indices.size()};

    if (!g.target || !g.cmd) return;  // nothing to draw into (e.g. minimized window)
    if (g.vertices.empty() && !g.clear) return;

    if (!g.vertices.empty() && !upload_geometry()) return;

    SDL_GPUColorTargetInfo target = {};
    target.texture                = g.target;
    target.load_op                = g.clear ? SDL_GPU_LOADOP_CLEAR : SDL_GPU_LOADOP_LOAD;
    target.store_op               = SDL_GPU_STOREOP_STORE;
    target.clear_color            = {g.clear_color.r, g.clear_color.g, g.clear_color.b, g.clear_color.a};

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(g.cmd, &target, 1, nullptr);
    if (!g.vertices.empty()) {
        const SDL_GPUBufferBinding vertex_binding = {g.vbuf, 0};
        SDL_BindGPUVertexBuffers(pass, 0, &vertex_binding, 1);
        const SDL_GPUBufferBinding index_binding = {g.ibuf, 0};
        SDL_BindGPUIndexBuffer(pass, &index_binding, SDL_GPU_INDEXELEMENTSIZE_32BIT);

        EffectUniforms uniforms = {};
        uniforms.time           = static_cast<f32>(nether::time_seconds());
        uniforms.resolution[0]  = static_cast<f32>(g.width);
        uniforms.resolution[1]  = static_cast<f32>(g.height);

        u32 bound_matrix = 0xFFFFFFFFu;
        u32 bound_params = 0xFFFFFFFFu;
        SDL_GPUGraphicsPipeline* bound_pipeline = nullptr;
        for (const Batch& b : g.batches) {
            if (b.index_count == 0) continue;
            // an effect destroyed since it was set draws with the default shader
            const u32 effect = b.effect != 0 && gfx::effect_valid({b.effect}) ? b.effect : 0;
            SDL_GPUGraphicsPipeline* pipeline = get_pipeline(g.format, b.blend, effect);
            if (!pipeline) continue;
            if (pipeline != bound_pipeline) {
                SDL_BindGPUGraphicsPipeline(pass, pipeline);
                bound_pipeline = pipeline;
                bound_matrix   = 0xFFFFFFFFu;  // re-push uniforms after a pipeline switch
                bound_params   = 0xFFFFFFFFu;
            }
            if (effect != 0 && b.params != bound_params) {
                SDL_memcpy(uniforms.params, g.params[b.params].v, sizeof(uniforms.params));
                SDL_PushGPUFragmentUniformData(g.cmd, 0, &uniforms, sizeof(uniforms));
                bound_params = b.params;
            }
            if (b.matrix != bound_matrix) {
                SDL_PushGPUVertexUniformData(g.cmd, 0, &g.matrices[b.matrix], sizeof(Mat4));
                bound_matrix = b.matrix;
            }
            const SDL_GPUTextureSamplerBinding binding = {b.texture, b.sampler};
            SDL_BindGPUFragmentSamplers(pass, 0, &binding, 1);
            SDL_DrawGPUIndexedPrimitives(pass, b.index_count, 1, b.first_index, 0, 0);
            ++g.stats.draw_calls;
        }
    }
    SDL_EndGPURenderPass(pass);
}

void set_camera(const Camera2D& camera) {
    g.camera     = camera;
    g.has_camera = true;
    const f32 hw = static_cast<f32>(g.width) * 0.5f;
    const f32 hh = static_cast<f32>(g.height) * 0.5f;
    if (hw == 0.0f || hh == 0.0f) {
        push_matrix(Mat4::identity());
        return;
    }
    push_matrix(ortho(-hw, hw, hh, -hh) * camera_view(camera));
}

void set_blend(Blend blend) { g.blend = blend; }
Blend blend() { return g.blend; }

void set_effect(gfx::Effect effect, const f32* params, u32 param_count) {
    if (!g.in_pass) return;
    if (effect.id != 0 && !gfx::effect_valid(effect)) effect = {};
    g.effect = effect.id;
    if (effect.id == 0) return;
    EffectParams p = {};
    if (params) SDL_memcpy(p.v, params, sizeof(f32) * (param_count < 16 ? param_count : 16));
    // same numbers as last time: keep batching with them
    if (!g.params.empty() && SDL_memcmp(&g.params.back(), &p, sizeof(p)) == 0) return;
    g.params.push(p);
}
gfx::Effect effect() { return {g.effect}; }

void set_screen_space() {
    g.has_camera = false;
    if (g.width == 0 || g.height == 0) {
        push_matrix(Mat4::identity());
        return;
    }
    push_matrix(ortho(0.0f, static_cast<f32>(g.width), static_cast<f32>(g.height), 0.0f));
}

Vec2 target_size() { return {static_cast<f32>(g.width), static_cast<f32>(g.height)}; }

Rect visible_rect() {
    const f32 w = static_cast<f32>(g.width), h = static_cast<f32>(g.height);
    if (!g.has_camera) return {0, 0, w, h};
    const Vec2 corners[4] = {screen_to_world(g.camera, {0, 0}), screen_to_world(g.camera, {w, 0}),
                             screen_to_world(g.camera, {w, h}), screen_to_world(g.camera, {0, h})};
    Vec2 lo = corners[0], hi = corners[0];
    for (const Vec2& c : corners) {
        lo = {SDL_min(lo.x, c.x), SDL_min(lo.y, c.y)};
        hi = {SDL_max(hi.x, c.x), SDL_max(hi.y, c.y)};
    }
    return {lo.x, lo.y, hi.x - lo.x, hi.y - lo.y};
}

Vec2 screen_to_world(const Camera2D& camera, Vec2 screen) {
    const Vec2 centered = screen - Vec2{static_cast<f32>(g.width) * 0.5f, static_cast<f32>(g.height) * 0.5f};
    return transform_point(inverse_affine_2d(camera_view(camera)), centered);
}

Vec2 world_to_screen(const Camera2D& camera, Vec2 world) {
    return transform_point(camera_view(camera), world) +
           Vec2{static_cast<f32>(g.width) * 0.5f, static_cast<f32>(g.height) * 0.5f};
}

void sprite(const Sprite& s) {
    if (!g.in_pass) return;
    SDL_GPUTexture* tex = gfx::detail::texture_gpu(s.texture);
    if (!tex) return;  // invalid or destroyed texture: draw nothing

    const f32 tw  = static_cast<f32>(gfx::texture_width(s.texture));
    const f32 th  = static_cast<f32>(gfx::texture_height(s.texture));
    Rect      src = s.source;
    if (src.w == 0.0f || src.h == 0.0f) src = {0.0f, 0.0f, tw, th};
    Vec2 size = s.size;
    if (size.x == 0.0f && size.y == 0.0f) size = {src.w, src.h};

    f32 u0 = src.x / tw, v0 = src.y / th;
    f32 u1 = (src.x + src.w) / tw, v1 = (src.y + src.h) / th;
    if (s.flip_x) {
        const f32 t = u0;
        u0          = u1;
        u1          = t;
    }
    if (s.flip_y) {
        const f32 t = v0;
        v0          = v1;
        v1          = t;
    }

    const f32 ox = -s.origin.x * size.x;
    const f32 oy = -s.origin.y * size.y;
    Vec2      p[4] = {{ox, oy}, {ox + size.x, oy}, {ox + size.x, oy + size.y}, {ox, oy + size.y}};
    if (s.rotation != 0.0f) {
        const f32 c = SDL_cosf(s.rotation);
        const f32 sn = SDL_sinf(s.rotation);
        for (Vec2& q : p) q = {q.x * c - q.y * sn, q.x * sn + q.y * c};
    }
    for (Vec2& q : p) q += s.position;

    const Vec2 uv[4] = {{u0, v0}, {u1, v0}, {u1, v1}, {u0, v1}};
    use_texture(tex, gfx::detail::texture_sampler(s.texture));
    push_quad(p, uv, pack_color(s.color));
}

void texture(gfx::Texture texture, Vec2 position, gfx::Color tint) {
    Sprite s;
    s.texture  = texture;
    s.position = position;
    s.color    = tint;
    sprite(s);
}

void rect(Rect r, gfx::Color color) {
    const Vec2 p[4] = {{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}};
    push_solid_quad(p, color);
}

void rect_outline(Rect r, f32 t, gfx::Color color) {
    rect({r.x, r.y, r.w, t}, color);                      // top
    rect({r.x, r.y + r.h - t, r.w, t}, color);            // bottom
    rect({r.x, r.y + t, t, r.h - 2.0f * t}, color);       // left
    rect({r.x + r.w - t, r.y + t, t, r.h - 2.0f * t}, color);  // right
}

void line(Vec2 a, Vec2 b, f32 thickness, gfx::Color color) {
    const Vec2 d   = b - a;
    const f32  len = length(d);
    if (len <= 0.0f) return;
    const Vec2 n    = Vec2{-d.y, d.x} * (thickness * 0.5f / len);
    const Vec2 p[4] = {a + n, b + n, b - n, a - n};
    push_solid_quad(p, color);
}

void circle(Vec2 center, f32 radius, gfx::Color color, i32 segments) {
    if (!g.in_pass || radius <= 0.0f || !use_white()) return;
    if (segments < 3) segments = 3;
    if (segments > 256) segments = 256;
    const u32 n     = static_cast<u32>(segments);
    const u32 rgba  = pack_color(color);
    const u32 base  = g.vertices.size();
    Vertex*   v     = g.vertices.push_n(n + 1);
    v[0]            = {center.x, center.y, 0.5f, 0.5f, rgba};
    for (u32 i = 0; i < n; ++i) {
        const f32 angle = 2.0f * kPi * static_cast<f32>(i) / static_cast<f32>(n);
        v[i + 1] = {center.x + SDL_cosf(angle) * radius, center.y + SDL_sinf(angle) * radius, 0.5f, 0.5f, rgba};
    }
    u32* idx = g.indices.push_n(n * 3);
    for (u32 i = 0; i < n; ++i) {
        idx[i * 3 + 0] = base;
        idx[i * 3 + 1] = base + 1 + i;
        idx[i * 3 + 2] = base + 1 + (i + 1) % n;
    }
    g.batches.back().index_count += n * 3;
}

void circle_outline(Vec2 center, f32 radius, f32 thickness, gfx::Color color, i32 segments) {
    if (!g.in_pass || radius <= 0.0f || thickness <= 0.0f || !use_white()) return;
    if (segments < 3) segments = 3;
    if (segments > 256) segments = 256;
    const f32 outer = radius + thickness * 0.5f;
    const f32 inner = radius > thickness * 0.5f ? radius - thickness * 0.5f : 0.0f;
    const u32 n     = static_cast<u32>(segments);
    const u32 rgba  = pack_color(color);
    const u32 base  = g.vertices.size();
    Vertex*   v     = g.vertices.push_n(n * 2);
    for (u32 i = 0; i < n; ++i) {
        const f32 angle = 2.0f * kPi * static_cast<f32>(i) / static_cast<f32>(n);
        const f32 c = SDL_cosf(angle), s = SDL_sinf(angle);
        v[i * 2]     = {center.x + c * outer, center.y + s * outer, 0.5f, 0.5f, rgba};
        v[i * 2 + 1] = {center.x + c * inner, center.y + s * inner, 0.5f, 0.5f, rgba};
    }
    u32* idx = g.indices.push_n(n * 6);
    for (u32 i = 0; i < n; ++i) {
        const u32 o0 = base + i * 2, i0 = o0 + 1;
        const u32 o1 = base + ((i + 1) % n) * 2, i1 = o1 + 1;
        idx[i * 6 + 0] = o0;
        idx[i * 6 + 1] = o1;
        idx[i * 6 + 2] = i1;
        idx[i * 6 + 3] = o0;
        idx[i * 6 + 4] = i1;
        idx[i * 6 + 5] = i0;
    }
    g.batches.back().index_count += n * 6;
}

void triangle(Vec2 a, Vec2 b, Vec2 c, gfx::Color color) {
    if (!g.in_pass || !use_white()) return;
    const u32 rgba = pack_color(color);
    const u32 base = g.vertices.size();
    Vertex*   v    = g.vertices.push_n(3);
    v[0]           = {a.x, a.y, 0.5f, 0.5f, rgba};
    v[1]           = {b.x, b.y, 0.5f, 0.5f, rgba};
    v[2]           = {c.x, c.y, 0.5f, 0.5f, rgba};
    u32* idx       = g.indices.push_n(3);
    idx[0]         = base;
    idx[1]         = base + 1;
    idx[2]         = base + 2;
    g.batches.back().index_count += 3;
}

Stats last_stats() { return g.stats; }

namespace detail {

void push_textured_quad(gfx::Texture texture, const Vec2 p[4], const Vec2 uv[4], gfx::Color color) {
    if (!g.in_pass) return;
    SDL_GPUTexture* tex = gfx::detail::texture_gpu(texture);
    if (!tex) return;
    use_texture(tex, gfx::detail::texture_sampler(texture));
    push_quad(p, uv, pack_color(color));
}

void forget_effect(u32 effect_id) {
    for (i32 i = 0; i < g.pipeline_count;) {
        if (g.pipelines[i].effect == effect_id) {
            SDL_ReleaseGPUGraphicsPipeline(gfx::device(), g.pipelines[i].pipeline);
            g.pipelines[i] = g.pipelines[--g.pipeline_count];
        } else {
            ++i;
        }
    }
}

bool init() {
    g.vs = gfx::create_shader(nether_shaders::sprite_vert);
    g.fs = gfx::create_shader(nether_shaders::sprite_frag);
    return g.vs && g.fs;
}

void shutdown() {
    SDL_GPUDevice* dev = gfx::device();
    for (i32 i = 0; i < g.pipeline_count; ++i) SDL_ReleaseGPUGraphicsPipeline(dev, g.pipelines[i].pipeline);
    if (g.vs) SDL_ReleaseGPUShader(dev, g.vs);
    if (g.fs) SDL_ReleaseGPUShader(dev, g.fs);
    if (g.vbuf) SDL_ReleaseGPUBuffer(dev, g.vbuf);
    if (g.ibuf) SDL_ReleaseGPUBuffer(dev, g.ibuf);
    if (g.tbuf) SDL_ReleaseGPUTransferBuffer(dev, g.tbuf);
    g = State();  // frees the CPU arrays too
}

}  // namespace detail
}  // namespace nether::draw
