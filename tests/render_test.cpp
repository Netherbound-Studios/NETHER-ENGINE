// Rendering tests: draw into offscreen textures on the real GPU, read the
// pixels back and check them. Needs a GPU; exits with 77 (skipped) without one.

#include "gfx/gfx_internal.h"
#include "test.h"

#include <nether/nether.h>

#include <SDL3/SDL.h>

#if defined(_MSC_VER)
    #pragma warning(push, 0)
#endif
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <stb_image_write.h>
#if defined(_MSC_VER)
    #pragma warning(pop)
#endif

using namespace nether;

namespace {

constexpr u32 kSize = 64;

struct Pixel {
    u8 r, g, b, a;
};

gfx::Texture make_target() {
    gfx::TextureDesc desc;
    desc.width         = kSize;
    desc.height        = kSize;
    desc.render_target = true;
    return gfx::create_texture(desc);
}

// Renders `body` into `target` (cleared to `clear`) and reads the result back.
template <typename Body>
void render(gfx::Texture target, gfx::Color clear, Body body, Array<u8>& pixels) {
    gfx::Frame frame = gfx::begin_offscreen_frame();
    draw::Pass pass;
    pass.target      = target;
    pass.clear       = true;
    pass.clear_color = clear;
    draw::begin(frame, pass);
    body();
    draw::end();
    gfx::end_offscreen_frame(frame, /*wait=*/true);
    gfx::download_texture(target, pixels);
}

Pixel at(const Array<u8>& pixels, u32 x, u32 y) {
    const u8* p = pixels.data() + (y * kSize + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

bool near(Pixel p, u8 r, u8 g, u8 b, int tolerance = 2) {
    auto close = [&](u8 a, u8 e) { return a >= e - tolerance && a <= e + tolerance; };
    return close(p.r, r) && close(p.g, g) && close(p.b, b);
}

// 2x2 texture: red, green / blue, white.
gfx::Texture make_quad_texture() {
    const u8 px[16] = {255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255};
    gfx::TextureDesc desc;
    desc.width  = 2;
    desc.height = 2;
    desc.filter = gfx::Filter::Nearest;
    desc.pixels = px;
    return gfx::create_texture(desc);
}

gfx::Texture g_target;

}  // namespace

NETHER_TEST(clear_fills_target) {
    Array<u8> px;
    render(g_target, gfx::kRed, [] {}, px);
    CHECK(px.size() == kSize * kSize * 4);
    CHECK(near(at(px, 0, 0), 255, 0, 0));
    CHECK(near(at(px, 63, 63), 255, 0, 0));
}

NETHER_TEST(screen_space_origin_is_top_left_y_down) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] {
        draw::rect({0, 0, 16, 16}, gfx::kGreen);    // top-left
        draw::rect({48, 48, 16, 16}, gfx::kBlue);   // bottom-right
    }, px);
    CHECK(near(at(px, 4, 4), 0, 255, 0));
    CHECK(near(at(px, 60, 60), 0, 0, 255));
    CHECK(near(at(px, 60, 4), 0, 0, 0));   // top-right untouched
    CHECK(near(at(px, 4, 60), 0, 0, 0));   // bottom-left untouched
    CHECK(near(at(px, 16, 16), 0, 0, 0));  // rect edge is exclusive
}

NETHER_TEST(alpha_blending) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] { draw::rect({0, 0, 64, 64}, {1.0f, 0.0f, 0.0f, 0.5f}); }, px);
    CHECK(near(at(px, 10, 10), 128, 0, 0));
}

NETHER_TEST(sprite_texels_and_flip) {
    const gfx::Texture tex = make_quad_texture();
    Array<u8>          px;
    render(g_target, gfx::kBlack, [&] {
        draw::Sprite s;
        s.texture = tex;
        s.size    = {32, 32};  // nearest filter: each texel becomes a 16x16 block
        draw::sprite(s);
        s.position = {32, 32};
        s.flip_x   = true;
        draw::sprite(s);
    }, px);
    // Unflipped at (0,0): red | green / blue | white
    CHECK(near(at(px, 4, 4), 255, 0, 0));
    CHECK(near(at(px, 20, 4), 0, 255, 0));
    CHECK(near(at(px, 4, 20), 0, 0, 255));
    CHECK(near(at(px, 20, 20), 255, 255, 255));
    // flip_x at (32,32): green | red / white | blue
    CHECK(near(at(px, 36, 36), 0, 255, 0));
    CHECK(near(at(px, 52, 36), 255, 0, 0));
    CHECK(near(at(px, 36, 52), 255, 255, 255));
    CHECK(near(at(px, 52, 52), 0, 0, 255));
    gfx::destroy_texture(tex);
}

NETHER_TEST(sprite_tint_and_source_rect) {
    const gfx::Texture tex = make_quad_texture();
    Array<u8>          px;
    render(g_target, gfx::kBlack, [&] {
        draw::Sprite s;
        s.texture = tex;
        s.source  = {1, 1, 1, 1};  // just the white texel
        s.size    = {16, 16};
        s.color   = {1.0f, 0.5f, 0.0f, 1.0f};
        draw::sprite(s);
    }, px);
    CHECK(near(at(px, 8, 8), 255, 128, 0));
    CHECK(near(at(px, 20, 8), 0, 0, 0));
    gfx::destroy_texture(tex);
}

NETHER_TEST(sprite_rotation_and_origin) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] {
        draw::Sprite s;
        s.texture  = gfx::white_texture();
        s.position = {32, 32};
        s.size     = {40, 4};       // a horizontal bar...
        s.origin   = {0.5f, 0.5f};  // ...centered on (32,32)...
        s.rotation = kPi * 0.5f;    // ...rotated to vertical
        draw::sprite(s);
    }, px);
    CHECK(near(at(px, 32, 15), 255, 255, 255));  // inside the now-vertical bar
    CHECK(near(at(px, 32, 48), 255, 255, 255));
    CHECK(near(at(px, 15, 32), 0, 0, 0));        // where the horizontal bar would have been
}

NETHER_TEST(camera_centers_and_zooms) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] {
        draw::Camera2D cam;
        cam.position = {100, 100};  // world (100,100) at the center of the target
        cam.zoom     = 2.0f;
        draw::set_camera(cam);
        draw::rect({100, 100, 8, 8}, gfx::kGreen);  // 16x16 on screen, from the center
        draw::set_screen_space();
        draw::rect({0, 0, 4, 4}, gfx::kBlue);  // back to pixels
    }, px);
    CHECK(near(at(px, 33, 33), 0, 255, 0));
    CHECK(near(at(px, 46, 46), 0, 255, 0));
    CHECK(near(at(px, 49, 49), 0, 0, 0));
    CHECK(near(at(px, 30, 30), 0, 0, 0));
    CHECK(near(at(px, 1, 1), 0, 0, 255));
}

NETHER_TEST(screen_world_round_trip) {
    Array<u8>      px;
    draw::Camera2D cam;
    cam.position = {10, -20};
    cam.zoom     = 3.0f;
    cam.rotation = 0.7f;
    Vec2 world, back;
    render(g_target, gfx::kBlack, [&] {
        world = draw::screen_to_world(cam, {12, 40});
        back  = draw::world_to_screen(cam, world);
    }, px);
    CHECK(SDL_fabsf(back.x - 12.0f) < 0.01f && SDL_fabsf(back.y - 40.0f) < 0.01f);
    CHECK(SDL_fabsf(draw::world_to_screen(cam, cam.position).x - 32.0f) < 0.01f);
}

NETHER_TEST(shapes) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] {
        draw::circle({16, 16}, 10, gfx::kRed);
        draw::line({40, 8}, {60, 8}, 4, gfx::kGreen);
        draw::triangle({40, 40}, {60, 40}, {40, 60}, gfx::kBlue);
        draw::rect_outline({2, 40, 20, 20}, 2, gfx::kWhite);
    }, px);
    CHECK(near(at(px, 16, 16), 255, 0, 0));
    CHECK(near(at(px, 16, 4), 0, 0, 0));      // outside the circle
    CHECK(near(at(px, 50, 8), 0, 255, 0));
    CHECK(near(at(px, 50, 12), 0, 0, 0));
    CHECK(near(at(px, 44, 44), 0, 0, 255));
    CHECK(near(at(px, 58, 58), 0, 0, 0));     // other half of the square
    CHECK(near(at(px, 3, 50), 255, 255, 255));  // outline edge
    CHECK(near(at(px, 12, 50), 0, 0, 0));       // outline interior
}

NETHER_TEST(batching_merges_draw_calls) {
    const gfx::Texture a = make_quad_texture();
    const gfx::Texture b = make_quad_texture();
    Array<u8>          px;

    render(g_target, gfx::kBlack, [] {
        for (int i = 0; i < 200; ++i) draw::rect({static_cast<f32>(i % 64), 0, 1, 1}, gfx::kWhite);
    }, px);
    CHECK(draw::last_stats().draw_calls == 1);
    CHECK(draw::last_stats().vertices == 800);

    render(g_target, gfx::kBlack, [&] {
        draw::texture(a, {0, 0});
        draw::texture(a, {4, 0});
        draw::texture(b, {8, 0});
        draw::texture(a, {12, 0});
    }, px);
    CHECK(draw::last_stats().draw_calls == 3);  // a,a | b | a

    gfx::destroy_texture(a);
    gfx::destroy_texture(b);
}

NETHER_TEST(png_decode_round_trip) {
    // Encode a 3x2 image to PNG in memory, decode it through the engine, read it back.
    const u8 src[3 * 2 * 4] = {
        255, 0,   0,   255, 0,   255, 0,   255, 0,   0,   255, 255,
        10,  20,  30,  255, 200, 100, 50,  255, 255, 255, 255, 128,
    };
    struct Buf {
        Array<u8> bytes;
    } png;
    auto write = [](void* ctx, void* data, int size) {
        auto* out = static_cast<Buf*>(ctx);
        u8*   dst = out->bytes.push_n(static_cast<u32>(size));
        SDL_memcpy(dst, data, static_cast<usize>(size));
    };
    CHECK(stbi_write_png_to_func(write, &png, 3, 2, 4, src, 3 * 4) != 0);

    const gfx::Texture tex = gfx::load_texture_from_memory(png.bytes.data(), png.bytes.size());
    CHECK(gfx::texture_valid(tex));
    CHECK(gfx::texture_width(tex) == 3 && gfx::texture_height(tex) == 2);

    Array<u8> back;
    CHECK(gfx::download_texture(tex, back));
    CHECK(back.size() == sizeof(src) && SDL_memcmp(back.data(), src, sizeof(src)) == 0);
    gfx::destroy_texture(tex);

    CHECK(gfx::load_texture_from_memory("not an image", 12).id == 0);
}

NETHER_TEST(stale_handles_are_rejected) {
    const gfx::Texture first = make_quad_texture();
    CHECK(gfx::texture_valid(first));
    gfx::destroy_texture(first);
    CHECK(!gfx::texture_valid(first));
    const gfx::Texture second = make_quad_texture();  // reuses the slot
    CHECK(gfx::texture_valid(second));
    CHECK(!gfx::texture_valid(first));  // old handle still invalid: generation changed
    CHECK(first != second);
    gfx::destroy_texture(first);        // no-op, must not destroy `second`
    CHECK(gfx::texture_valid(second));
    gfx::destroy_texture(second);
    gfx::destroy_texture(gfx::white_texture());  // engine-owned: ignored
    CHECK(gfx::texture_valid(gfx::white_texture()));

    // Drawing with an invalid texture draws nothing and doesn't crash.
    Array<u8> px;
    render(g_target, gfx::kBlack, [&] { draw::texture(first, {0, 0}); }, px);
    CHECK(near(at(px, 0, 0), 0, 0, 0));
}

NETHER_TEST(default_font_metrics) {
    const gfx::Font f = gfx::default_font();
    CHECK(gfx::font_valid(f));
    CHECK(gfx::font_size(f) == 13.0f);
    const f32 lh = gfx::font_line_height(f);
    CHECK(lh > 10.0f && lh < 20.0f);

    const Vec2 one  = gfx::measure_text(f, "A");
    const Vec2 four = gfx::measure_text(f, "AAAA");
    CHECK(one.x > 0.0f && SDL_fabsf(four.x - 4.0f * one.x) < 0.01f);  // monospace
    CHECK(SDL_fabsf(one.y - lh) < 0.01f);
    const Vec2 two_lines = gfx::measure_text(f, "AA\nA");
    CHECK(SDL_fabsf(two_lines.y - 2.0f * lh) < 0.01f);
    CHECK(SDL_fabsf(two_lines.x - 2.0f * one.x) < 0.01f);  // widest line
    CHECK(SDL_fabsf(gfx::measure_text(f, "AA", 2.0f).x - 4.0f * one.x) < 0.01f);
    CHECK(gfx::measure_text(f, "").x == 0.0f);
    // Latin-1 has glyphs; other scripts fall back to '?' with the same advance.
    CHECK(SDL_fabsf(gfx::measure_text(f, "\xC3\xA9").x - one.x) < 0.01f);       // é
    CHECK(SDL_fabsf(gfx::measure_text(f, "\xE6\x97\xA5").x - one.x) < 0.01f);   // 日
}

NETHER_TEST(text_renders_where_asked) {
    Array<u8> px;
    Vec2      size;
    render(g_target, gfx::kBlack, [&] {
        size = gfx::measure_text(gfx::default_font(), "##");
        draw::text("##", {20, 20}, gfx::kGreen);
    }, px);
    // Some pixel inside the text box is green; nothing outside it is lit.
    int lit_inside = 0, lit_outside = 0;
    for (u32 y = 0; y < kSize; ++y) {
        for (u32 x = 0; x < kSize; ++x) {
            const Pixel p      = at(px, x, y);
            const bool  lit    = p.g > 128;
            const bool  inside = x >= 20 && x < 20 + static_cast<u32>(size.x) + 1 && y >= 20 &&
                                y < 20 + static_cast<u32>(size.y) + 1;
            if (lit && inside) ++lit_inside;
            if (lit && !inside) ++lit_outside;
            if (lit && p.r > 50) ++lit_outside;  // tint must be pure green
        }
    }
    CHECK(lit_inside > 10);
    CHECK(lit_outside == 0);
}

NETHER_TEST(load_and_destroy_fonts) {
    Array<u8> ttf;
    CHECK(fs::read_file(NETHER_TEST_FONT_PATH, ttf));
    const gfx::Font big = gfx::load_font_from_memory(ttf.data(), ttf.size(), 26.0f);
    CHECK(gfx::font_valid(big));
    CHECK(SDL_fabsf(gfx::font_line_height(big) - 2.0f * gfx::font_line_height(gfx::default_font())) < 1.0f);

    Array<u8> px;
    render(g_target, gfx::kBlack, [&] { draw::text(big, "#", {0, 0}, gfx::kWhite); }, px);
    int lit = 0;
    for (u32 i = 0; i < kSize * kSize; ++i) lit += px[i * 4] > 128 ? 1 : 0;
    CHECK(lit > 40);

    gfx::destroy_font(big);
    CHECK(!gfx::font_valid(big));
    render(g_target, gfx::kBlack, [&] { draw::text(big, "#", {0, 0}); }, px);  // stale: draws nothing
    CHECK(near(at(px, 4, 4), 0, 0, 0));

    gfx::destroy_font(gfx::default_font());  // engine-owned: ignored
    CHECK(gfx::font_valid(gfx::default_font()));
    CHECK(gfx::load_font_from_memory("nope", 4, 12.0f).id == 0);
}

NETHER_TEST(blend_modes) {
    Array<u8> px;
    render(g_target, {0.25f, 0.0f, 0.0f, 1.0f}, [] {
        draw::set_blend(draw::Blend::Additive);
        draw::rect({0, 0, 16, 64}, {1.0f, 0.0f, 0.0f, 0.5f});  // 64 + 128
        draw::rect({0, 0, 8, 64}, {0.0f, 1.0f, 0.0f, 1.0f});
        draw::set_blend(draw::Blend::Opaque);
        draw::rect({16, 0, 16, 64}, {0.0f, 0.0f, 1.0f, 0.25f});  // replaces color and alpha
        draw::set_blend(draw::Blend::Multiply);
        draw::rect({32, 0, 16, 64}, {0.5f, 0.0f, 0.0f, 1.0f});  // 64 * 0.5
        draw::set_blend(draw::Blend::Alpha);
        draw::rect({48, 0, 16, 64}, {0.0f, 0.0f, 1.0f, 0.5f});
    }, px);
    CHECK(near(at(px, 12, 10), 192, 0, 0));
    CHECK(near(at(px, 4, 10), 192, 255, 0));
    CHECK(at(px, 4, 10).a == 255);  // additive keeps destination alpha
    CHECK(near(at(px, 20, 10), 0, 0, 255));
    CHECK(at(px, 20, 10).a >= 62 && at(px, 20, 10).a <= 66);
    CHECK(near(at(px, 36, 10), 32, 0, 0));
    CHECK(near(at(px, 52, 10), 32, 0, 128));
    CHECK(draw::blend() == draw::Blend::Alpha);
}

NETHER_TEST(begin_resets_blend) {
    Array<u8> px;
    render(g_target, gfx::kBlack, [] { draw::set_blend(draw::Blend::Additive); }, px);
    render(g_target, gfx::kBlack, [] { CHECK(draw::blend() == draw::Blend::Alpha); }, px);
}

NETHER_TEST(texture_wrap_repeat) {
    const gfx::Texture tex = make_quad_texture();
    Array<u8>          px;
    auto               draw_tiled = [&] {
        draw::Sprite s;
        s.texture = tex;
        s.source  = {0, 0, 4, 4};  // twice the texture: tiles when repeating
        s.size    = {32, 32};      // 8 px per texel
        draw::sprite(s);
    };
    gfx::set_texture_sampling(tex, gfx::Filter::Nearest, gfx::Wrap::Repeat);
    render(g_target, gfx::kBlack, draw_tiled, px);
    CHECK(near(at(px, 4, 4), 255, 0, 0));
    CHECK(near(at(px, 12, 4), 0, 255, 0));
    CHECK(near(at(px, 20, 4), 255, 0, 0));  // tiled again
    CHECK(near(at(px, 28, 28), 255, 255, 255));

    gfx::set_texture_sampling(tex, gfx::Filter::Nearest, gfx::Wrap::Clamp);
    render(g_target, gfx::kBlack, draw_tiled, px);
    CHECK(near(at(px, 20, 4), 0, 255, 0));  // edge texel stretched
    gfx::destroy_texture(tex);
}

gfx::Effect make_effect(const char* source, char* error = nullptr, usize error_size = 0) {
    return gfx::create_effect(source, SDL_strlen(source), "test.hlsl", error, error_size);
}

// Custom pixel shaders: params, texture sampling through tex(), pixel position,
// resolution, batching with other draws and the default shader around them.
NETHER_TEST(shader_effects) {
    CHECK(gfx::effects_supported());
    // swaps red and blue of what's drawn, then mixes in params[0]
    const gfx::Effect swap = make_effect(
        "float4 effect(float2 uv, float4 color, float2 pixel) {\n"
        "    float4 c = tex(uv) * color;\n"
        "    return float4(c.b, c.g, c.r, c.a) + params[0];\n"
        "}\n");
    // left half of the target green, right half blue: from pixel / resolution
    const gfx::Effect halves = make_effect(
        "float4 effect(float2 uv, float4 color, float2 pixel) {\n"
        "    return pixel.x < resolution.x * 0.5 ? float4(0, 1, 0, 1) : float4(0, 0, 1, 1);\n"
        "}\n");
    CHECK(swap.id != 0 && halves.id != 0 && swap.id != halves.id);
    const gfx::Texture tex = make_quad_texture();

    Array<u8> px;
    render(g_target, gfx::kBlack, [&] {
        draw::rect({0, 0, 8, 8}, {1, 0, 0, 1});  // default shader: red
        draw::set_effect(swap);
        draw::rect({8, 0, 8, 8}, {1, 0, 0, 1});  // swapped: blue
        draw::Sprite s;
        s.texture  = tex;
        s.position = {0, 8};
        s.size     = {16, 16};  // texel (0,0) red -> blue, (1,0) green stays
        draw::sprite(s);
        const f32 add[4] = {0.0f, 0.5f, 0.0f, 0.0f};
        draw::set_effect(swap, add, 4);
        draw::rect({16, 0, 8, 8}, {1, 0, 0, 1});  // blue + half green
        draw::set_effect(halves);
        draw::rect({0, 32, 64, 8}, {1, 1, 1, 1});
        draw::set_effect({});
        draw::rect({24, 0, 8, 8}, {1, 0, 0, 1});  // default again
    }, px);
    CHECK(near(at(px, 4, 4), 255, 0, 0));
    CHECK(near(at(px, 12, 4), 0, 0, 255));
    CHECK(near(at(px, 2, 10), 0, 0, 255));
    CHECK(near(at(px, 12, 10), 0, 255, 0));
    CHECK(near(at(px, 20, 4), 0, 128, 255));
    CHECK(near(at(px, 10, 36), 0, 255, 0));
    CHECK(near(at(px, 50, 36), 0, 0, 255));
    CHECK(near(at(px, 28, 4), 255, 0, 0));

    // begin() resets to the default shader; a destroyed effect draws with it
    render(g_target, gfx::kBlack, [&] {
        CHECK(draw::effect().id == 0);
        draw::set_effect(swap);
        CHECK(draw::effect() == swap);
        gfx::destroy_effect(swap);
        draw::rect({0, 0, 8, 8}, {1, 0, 0, 1});
    }, px);
    CHECK(near(at(px, 4, 4), 255, 0, 0));
    CHECK(!gfx::effect_valid(swap));
    gfx::destroy_effect(swap);  // stale: ignored

    // compile errors come back with the game's file name and line
    char error[512];
    const gfx::Effect bad = make_effect("float4 effect(float2 uv, float4 color, float2 pixel) {\n"
                                        "    return nope;\n"
                                        "}\n",
                                        error, sizeof(error));
    CHECK(bad.id == 0);
    printf("  (expected) %s\n", error);
    CHECK(SDL_strstr(error, "test.hlsl") != nullptr);
    CHECK(SDL_strstr(error, "2") != nullptr);
    CHECK(SDL_strstr(error, "nope") != nullptr);

    gfx::destroy_effect(halves);
    gfx::destroy_texture(tex);
}

NETHER_TEST(decode_image_matches_texture_load) {
    Array<u8> file;
    CHECK(fs::read_file(NETHER_TEST_PNG_PATH, file));
    Array<u8> rgba;
    u32       w = 0, h = 0;
    CHECK(gfx::decode_image(file.data(), file.size(), rgba, w, h));
    CHECK(w > 0 && h > 0 && rgba.size() == w * h * 4);
    CHECK(!gfx::decode_image(file.data(), 8, rgba, w, h));  // truncated
    CHECK(rgba.empty());
}

// Tilemaps on the GPU: Tiled flip flags (h, d), an animated tile, a camera (culling path).
NETHER_TEST(tilemap_draws_flips_and_animation) {
    fs::set_asset_root(NETHER_TEST_DIR);
    const tilemap::Map map = tilemap::load("tilemaps/tiled_basic.tmj");
    CHECK(tilemap::valid(map));
    for (u32 i = 0; i < tilemap::layer_count(map); ++i) tilemap::set_layer_visible(map, i, false);
    tilemap::set_layer_visible(map, static_cast<u32>(tilemap::find_layer(map, "Deco")), true);
    Array<u8> px;
    // Deco row 1: (1,1) the left-black/right-white tile; (2,1) it flipped horizontally;
    // (3,1) the top-black/bottom-white tile flipped diagonally (-> left black, right white)
    render(g_target, gfx::rgba(0x404040ff), [&] { tilemap::draw(map, {-16, -16}); }, px);
    CHECK(near(at(px, 4, 8), 0, 0, 0) && near(at(px, 12, 8), 255, 255, 255));
    CHECK(near(at(px, 20, 8), 255, 255, 255) && near(at(px, 28, 8), 0, 0, 0));
    CHECK(near(at(px, 36, 8), 0, 0, 0) && near(at(px, 44, 8), 255, 255, 255));
    CHECK(near(at(px, 52, 8), 64, 64, 64));  // (4,1) is empty
    // (7,0) animates between tile 5 (white) and tile 6 (magenta)
    render(g_target, gfx::kBlack, [&] { tilemap::draw(map, {-112, 0}); }, px);
    const Pixel frame = at(px, 8, 8);
    CHECK(near(frame, 255, 255, 255) || near(frame, 255, 0, 255));
    // the ground row through a zoomed camera: only what's visible is drawn
    tilemap::set_layer_visible(map, static_cast<u32>(tilemap::find_layer(map, "Deco")), false);
    tilemap::set_layer_visible(map, 0, true);
    render(g_target, gfx::kBlack, [&] {
        draw::Camera2D cam;
        cam.position = {64, 88};  // the bottom row (y 80..96) across the middle
        cam.zoom     = 2.0f;
        draw::set_camera(cam);
        tilemap::draw(map);
    }, px);
    CHECK(near(at(px, 32, 20), 255, 0, 0));  // inside the red row (2x: y 16..48 on screen)
    CHECK(near(at(px, 32, 10), 0, 0, 0));    // above it: empty
    tilemap::destroy(map);
}

// Animation frames: placed by the sheet's origin, flipped in place; a trimmed Aseprite
// frame keeps its position inside the logical frame (and mirrors with a flip).
NETHER_TEST(animation_frames_origin_flip_trim) {
    fs::set_asset_root(NETHER_TEST_DIR);
    const animation::Sheet hero = animation::load("anim/hero.anim.json");  // origin (0.5, 1)
    animation::Player      p    = {hero};
    animation::play(p, "half");  // frame 7: left half black, right half white
    Array<u8> px;
    render(g_target, gfx::rgba(0x404040ff), [&] { animation::draw(p, {32, 32}); }, px);  // bottom-center at (32, 32)
    CHECK(near(at(px, 27, 24), 0, 0, 0) && near(at(px, 37, 24), 255, 255, 255));
    CHECK(near(at(px, 32, 34), 64, 64, 64));  // nothing below the origin
    render(g_target, gfx::rgba(0x404040ff), [&] { animation::draw(p, {32, 32}, {.flip_x = true}); }, px);
    CHECK(near(at(px, 27, 24), 255, 255, 255) && near(at(px, 37, 24), 0, 0, 0));

    const animation::Sheet ase = animation::load("anim/aseprite_array.json");  // origin (0, 0)
    animation::Player      q   = {ase};
    animation::play(q, "trimmed");  // only the white right half, 8 px in from the left
    render(g_target, gfx::rgba(0x404040ff), [&] { animation::draw(q, {8, 8}); }, px);
    CHECK(near(at(px, 12, 16), 64, 64, 64) && near(at(px, 20, 16), 255, 255, 255));
    render(g_target, gfx::rgba(0x404040ff), [&] { animation::draw(q, {8, 8}, {.flip_x = true}); }, px);
    CHECK(near(at(px, 12, 16), 255, 255, 255) && near(at(px, 20, 16), 64, 64, 64));
    animation::destroy(hero);
    animation::destroy(ase);
}

int main(int, char**) {
    if (!SDL_Init(SDL_INIT_VIDEO) || !gfx::detail::init(nullptr, false)) {
        printf("render_test: no GPU available (%s), skipping\n", SDL_GetError());
        SDL_Quit();
        return 77;
    }
    g_target = make_target();

    const int result = nether_test::run_all();

    gfx::destroy_texture(g_target);
    tilemap::detail::shutdown();  // like the app does: frees the registries
    animation::detail::shutdown();
    gfx::detail::shutdown();
    SDL_Quit();
    if (mem::live_allocations() != 0) {
        printf("render_test: %lld allocation(s) leaked\n", static_cast<long long>(mem::live_allocations()));
        return 1;
    }
    return result;
}
