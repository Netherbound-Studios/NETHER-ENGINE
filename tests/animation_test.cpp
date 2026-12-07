// nether::animation tests on tests/anim/: the .anim.json format (fps, durations,
// once, ping-pong), Aseprite exports (array and hash, tags in every direction,
// trimmed frames), players, errors, memory. No GPU needed.

#include "test.h"

#include "nether/nether.h"

using namespace nether;
using animation::Player;
using animation::Sheet;

namespace {
bool near(f64 a, f64 b, f64 tolerance = 0.001) { return SDL_fabs(a - b) <= tolerance; }
}  // namespace

NETHER_TEST(nether_sheet_format) {
    const Sheet s = animation::load("anim/hero.anim.json");
    CHECK(animation::valid(s));
    CHECK(near(animation::frame_size(s).x, 16) && near(animation::origin(s).y, 1.0));
    CHECK(animation::frame_count(s) == 8);  // 4 x 2 (columns/rows: no GPU to measure the image)
    CHECK(animation::animation_count(s) == 4);
    CHECK(SDL_strcmp(animation::animation_name(s, 1), "jump") == 0);
    CHECK(animation::find_animation(s, "wave") == 2 && animation::find_animation(s, "nope") == -1);
    CHECK(near(animation::animation_duration(s, 0), 0.4));          // 4 frames at 10 fps
    CHECK(near(animation::animation_duration(s, 1), 0.2));          // 50 + 150 ms
    CHECK(animation::animation_loop(s, 1) == animation::Loop::Once);
    CHECK(animation::animation_length(s, 2) == 4);                  // as authored...
    CHECK(near(animation::animation_duration(s, 2), 0.6));          // ...played 0 1 2 3 2 1
    animation::destroy(s);
}

NETHER_TEST(players_loop_finish_and_pingpong) {
    const Sheet s = animation::load("anim/hero.anim.json");
    Player      p = {s};
    animation::play(p, "idle");
    CHECK(animation::sheet_frame(p) == 0);
    CHECK(!animation::update(p, 0.15f));
    CHECK(animation::frame(p) == 1 && animation::sheet_frame(p) == 1);
    CHECK(animation::update(p, 0.3f));  // 0.45: wrapped
    CHECK(animation::frame(p) == 0);
    animation::play(p, "idle");          // the current one: keeps going
    CHECK(near(p.time, 0.05));
    animation::play(p, "idle", true);    // restart
    CHECK(near(p.time, 0.0));
    // once: 50 ms then 150 ms, then it stays on the last frame
    animation::play(p, "jump");
    animation::update(p, 0.06f);
    CHECK(animation::sheet_frame(p) == 5 && !p.finished);
    CHECK(animation::update(p, 0.2f));   // finished during this update
    CHECK(p.finished && animation::sheet_frame(p) == 5);
    CHECK(!animation::update(p, 1.0f));  // reported once
    // ping-pong: 0 1 2 3 2 1 0 ...
    animation::play(p, "wave");
    u32 seen[8];
    for (u32& f : seen) {
        f = animation::sheet_frame(p);
        animation::update(p, 0.1f);
    }
    const u32 expected[8] = {0, 1, 2, 3, 2, 1, 0, 1};
    CHECK(SDL_memcmp(seen, expected, sizeof(seen)) == 0);
    // speed and pause
    animation::play(p, "idle", true);
    p.speed = 2.0f;
    animation::update(p, 0.1f);
    CHECK(animation::frame(p) == 2);
    p.paused = true;
    animation::update(p, 1.0f);
    CHECK(animation::frame(p) == 2);
    // unknown names are ignored (logged)
    animation::play(p, "nope");
    CHECK(p.animation == 0);
    animation::destroy(s);
}

NETHER_TEST(aseprite_exports) {
    const Sheet a = animation::load("anim/aseprite_array.json");
    CHECK(animation::valid(a));
    CHECK(animation::frame_count(a) == 5);
    CHECK(near(animation::frame_size(a).x, 16));  // sourceSize, not the trimmed size
    CHECK(animation::animation_count(a) == 4);
    CHECK(near(animation::animation_duration(a, 0), 0.5));  // 100 + 100 + 200 + 100 ms
    Player p = {a};
    animation::play(p, "back");  // reverse: 3 2 1 0
    CHECK(animation::sheet_frame(p) == 3);
    animation::update(p, 0.15f);
    CHECK(animation::sheet_frame(p) == 2);
    animation::play(p, "bounce");  // ping-pong over 0..2: 0 1 2 1
    CHECK(animation::animation_loop(a, 2) == animation::Loop::PingPong);
    CHECK(near(animation::animation_duration(a, 2), 0.5));  // 100 + 100 + 200 + 100
    animation::destroy(a);

    const Sheet h = animation::load("anim/aseprite_hash.json");  // no tags: one "default"
    CHECK(animation::animation_count(h) == 1 && SDL_strcmp(animation::animation_name(h, 0), "default") == 0);
    CHECK(animation::animation_length(h, 0) == 3);
    animation::destroy(h);
}

NETHER_TEST(errors_say_why) {
    CHECK(!animation::valid(animation::load("anim/bad.anim.json")));
    CHECK(SDL_strstr(animation::error(), "frame 99") != nullptr);
    CHECK(!animation::valid(animation::load("anim/missing.anim.json")));
    CHECK(SDL_strstr(animation::error(), "cannot read") != nullptr);
    CHECK(!animation::valid(animation::load("tilemaps/tiles.tsj")));
    CHECK(SDL_strstr(animation::error(), "not an animation sheet") != nullptr);
}

NETHER_TEST(handles_and_memory) {
    animation::detail::shutdown();
    const i64   before = mem::live_allocations();
    const Sheet s      = animation::load("anim/hero.anim.json");
    animation::destroy(s);
    animation::destroy(s);
    CHECK(!animation::valid(s) && animation::animation_count(s) == 0);
    Player p = {s};
    animation::play(p, "idle");
    CHECK(!animation::update(p, 1.0f) && animation::sheet_frame(p) == 0);
    animation::load("anim/aseprite_array.json");
    animation::detail::shutdown();
    CHECK(mem::live_allocations() == before);
}

int main(int, char**) {
    fs::set_asset_root(NETHER_TEST_DIR);
    return nether_test::run_all();
}
