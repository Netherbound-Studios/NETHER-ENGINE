// nether::physics tests: falling and resting, character movement (ground, walls,
// sliding, slopes, one-way platforms, pushing), sensors and contacts, tags,
// queries, handles, and that the world frees everything it allocated.

#include "test.h"

#include "nether/nether.h"

using namespace nether;
using physics::Body;
using physics::Kind;

namespace {

constexpr f32 kDt = 1.0f / 60.0f;

void run(int ticks) {
    for (int i = 0; i < ticks; ++i) physics::step(kDt);
}

bool near(f32 a, f32 b, f32 tolerance = 1.0f) { return SDL_fabsf(a - b) <= tolerance; }

Body floor_at(f32 y) { return physics::create({.x = -1000, .y = y, .w = 3000, .h = 32, .tag = "floor"}); }

Body character(f32 x, f32 y, const char* tag = "player") {
    return physics::create({.kind = Kind::Character, .x = x, .y = y, .w = 16, .h = 24, .tag = tag});
}

// Applies gravity the way a game would, `ticks` times.
physics::MoveResult fall(Body c, int ticks, f32 dx = 0.0f) {
    physics::MoveResult r;
    f32                 vy = 0;
    for (int i = 0; i < ticks; ++i) {
        vy += 0.5f;
        r = physics::move(c, {dx, vy});
        if (r.on_ground) vy = 0;
        physics::step(kDt);
    }
    return r;
}

bool has_contact(Body self, Body other, bool began) {
    for (const physics::Contact& c : physics::contacts()) {
        if (c.self == self && c.other == other && c.began == began) return true;
    }
    return false;
}

}  // namespace

NETHER_TEST(physics_body_falls_and_rests_on_the_floor) {
    const Body floor = floor_at(400);
    const Body crate = physics::create({.kind = Kind::Physics, .x = 100, .y = 100, .w = 32, .h = 32, .tag = "crate"});
    CHECK(physics::valid(crate));
    bool landed = false;
    for (int i = 0; i < 240; ++i) {
        physics::step(kDt);
        if (has_contact(crate, floor, true) && has_contact(floor, crate, true)) landed = true;
    }
    CHECK(landed);
    CHECK(near(physics::position(crate).y, 400 - 32));  // resting on top
    CHECK(physics::touching(crate, floor));
    CHECK(physics::touching_tag(floor, "crate"));
    CHECK(near(physics::velocity(crate).y, 0.0f, 5.0f));
    physics::clear();
}

NETHER_TEST(character_lands_and_reports_ground) {
    floor_at(400);
    const Body p = character(100, 300);
    const physics::MoveResult r = fall(p, 120);
    CHECK(r.on_ground);
    CHECK(!r.on_wall && !r.on_ceiling);
    CHECK(near(physics::position(p).y + 24, 400));  // feet on the floor top
    CHECK(physics::last_move(p).on_ground);
    CHECK(physics::touching_tag(p, "floor"));
    physics::clear();
}

NETHER_TEST(character_stops_at_walls_and_slides_along_them) {
    floor_at(400);
    physics::create({.x = 200, .y = 0, .w = 32, .h = 400, .tag = "wall"});
    const Body p = character(100, 376);
    physics::MoveResult r;
    for (int i = 0; i < 60; ++i) {
        r = physics::move(p, {4, 1});  // right, pressing into the floor
        physics::step(kDt);
    }
    CHECK(r.on_wall);
    CHECK(r.on_ground);
    CHECK(near(physics::position(p).x + 16, 200));  // right side against the wall
    // diagonal into the wall: keeps sliding up
    const f32 y0 = physics::position(p).y;
    r            = physics::move(p, {5, -5});
    CHECK(r.on_wall);
    CHECK(near(physics::position(p).y, y0 - 5, 0.6f));
    physics::clear();
}

NETHER_TEST(character_walks_down_a_slope_without_leaving_it) {
    // a 30 degree ramp going down to the right, then flat floor
    physics::create({.x = 0, .y = 300, .w = 400, .h = 20, .angle = 0.5236f, .tag = "slope"});
    floor_at(500);
    const Body p = character(60, 200);
    fall(p, 60);
    CHECK(physics::last_move(p).on_ground);
    int airborne = 0;
    f32 vy       = 0;
    for (int i = 0; i < 40; ++i) {
        vy += 0.5f;
        const physics::MoveResult r = physics::move(p, {3, vy});
        if (r.on_ground) vy = 0;
        else ++airborne;
        physics::step(kDt);
    }
    CHECK(airborne <= 1);  // snapped to the slope while walking down
    CHECK(physics::position(p).x > 150);
    physics::clear();
}

NETHER_TEST(one_way_platforms_block_only_from_above) {
    const Body platform = physics::create({.x = 0, .y = 300, .w = 300, .h = 8, .one_way = true, .tag = "platform"});
    const Body p        = character(100, 320);  // below it
    // jump up through it
    for (int i = 0; i < 20; ++i) physics::move(p, {0, -4});
    CHECK(physics::position(p).y < 300 - 24);  // passed through
    // fall back: lands on it
    const physics::MoveResult r = fall(p, 60);
    CHECK(r.on_ground);
    CHECK(near(physics::position(p).y + 24, 300));
    // physics bodies: one above lands, one below passes up through
    const Body above = physics::create({.kind = Kind::Physics, .x = 200, .y = 200, .w = 20, .h = 20});
    const Body below = physics::create({.kind = Kind::Physics, .x = 250, .y = 340, .w = 20, .h = 20, .gravity_scale = 0});
    physics::set_velocity(below, {0, -300});
    run(90);
    CHECK(near(physics::position(above).y + 20, 300, 1.5f));
    CHECK(physics::position(below).y < 280);
    (void)platform;
    physics::clear();
}

NETHER_TEST(sensors_report_contacts_but_block_nothing) {
    floor_at(400);
    const Body coin = physics::create({.x = 140, .y = 360, .w = 16, .h = 16, .sensor = true, .tag = "coin"});
    const Body p    = character(100, 376);
    bool       got  = false;
    for (int i = 0; i < 30; ++i) {
        physics::move(p, {3, 1});
        physics::step(kDt);
        if (has_contact(coin, p, true) && has_contact(p, coin, true)) got = true;
    }
    CHECK(got);
    CHECK(physics::position(p).x > 160);  // walked through it
    // a physics body falling into a sensor
    const Body zone = physics::create({.x = 300, .y = 300, .w = 100, .h = 60, .sensor = true, .tag = "water"});
    const Body ball = physics::create({.kind = Kind::Physics, .shape = physics::Shape::Circle, .x = 340, .y = 200, .w = 16});
    bool       wet  = false;
    for (int i = 0; i < 60; ++i) {
        physics::step(kDt);
        if (has_contact(zone, ball, true)) wet = true;
    }
    CHECK(wet);
    physics::clear();
}

NETHER_TEST(ignore_and_tags_filter_collisions) {
    floor_at(400);
    physics::create({.x = 200, .y = 0, .w = 32, .h = 400, .tag = "ghost_wall"});
    const Body p = character(100, 376);
    physics::ignore(p, "ghost_wall");
    for (int i = 0; i < 60; ++i) {
        physics::move(p, {4, 1});
        physics::step(kDt);
    }
    CHECK(physics::position(p).x > 260);  // went through
    CHECK(!physics::touching_tag(p, "ghost_wall"));
    CHECK(SDL_strcmp(physics::tag(p), "player") == 0);
    CHECK(!physics::touching_tag(p, "no_such_tag"));
    physics::clear();
}

NETHER_TEST(raycasts_and_queries) {
    const Body wall = physics::create({.x = 200, .y = 0, .w = 32, .h = 400, .tag = "wall"});
    const Body box  = physics::create({.x = 50, .y = 50, .w = 20, .h = 20, .tag = "box"});
    physics::RayHit hit = physics::raycast({0, 100}, {500, 100});
    CHECK(hit.body == wall);
    CHECK(near(hit.point.x, 200));
    CHECK(near(hit.normal.x, -1.0f, 0.01f));
    CHECK(physics::raycast({0, 100}, {500, 100}, "box").body.id == 0);  // only boxes: misses
    CHECK(physics::raycast({0, 60}, {500, 60}, "box").body == box);

    Body found[8];
    CHECK(physics::query_rect(0, 0, 300, 300, found, 8) == 2);
    CHECK(physics::query_rect(0, 0, 300, 300, found, 8, "box") == 1 && found[0] == box);
    CHECK(physics::query_point({60, 60}, found, 8) == 1 && found[0] == box);
    CHECK(physics::query_point({10, 10}, found, 8) == 0);
    physics::clear();
}

NETHER_TEST(characters_step_up_low_ledges_only) {
    floor_at(400);
    physics::create({.x = 150, .y = 394, .w = 100, .h = 6, .tag = "step"});    // 6 px: climbed
    physics::create({.x = 300, .y = 380, .w = 100, .h = 20, .tag = "ledge"});  // 20 px: a wall
    const Body p = character(100, 300);  // 24 tall: steps up to 7.2 px
    fall(p, 60);
    fall(p, 120, 3.0f);  // walk right
    CHECK(physics::position(p).x + 16 > 150 + 1);  // got onto the step
    CHECK(near(physics::position(p).x + 16, 300, 1.0f));  // stopped at the high ledge
    CHECK(physics::last_move(p).on_ground);
    // step = 0: the small one blocks too
    const Body q = physics::create({.kind = Kind::Character, .x = 100, .y = 376, .w = 16, .h = 24, .step = 0});
    physics::destroy(p);
    fall(q, 60, 3.0f);
    CHECK(near(physics::position(q).x + 16, 150, 1.0f));
    physics::clear();
}

NETHER_TEST(polygon_slopes) {
    floor_at(400);
    // a 45 degree wedge rising to the right, as a tilemap slope tile would make it
    const Vec2 wedge[3] = {{0, 64}, {64, 0}, {64, 64}};
    const Body slope = physics::create({.x = 200, .y = 336, .points = wedge, .point_count = 3, .tag = "slope"});
    CHECK(physics::valid(slope));
    CHECK(near(physics::position(slope).x, 200) && near(physics::position(slope).y, 336));
    CHECK(near(physics::size(slope).x, 64) && near(physics::size(slope).y, 64));
    const Body p = character(120, 376);
    fall(p, 20);
    fall(p, 60, 2.0f);  // walk right, up the wedge
    CHECK(physics::position(p).y + 24 < 380);  // climbed
    CHECK(physics::last_move(p).on_ground);
    // a ball rolls down it (the character out of its way)
    physics::destroy(p);
    const Body ball = physics::create({.kind = Kind::Physics, .shape = physics::Shape::Circle, .x = 248, .y = 300, .w = 12});
    run(120);
    CHECK(physics::position(ball).x < 230);
    // degenerate points fall back to a box
    const Vec2 line[3] = {{0, 0}, {10, 0}, {20, 0}};
    CHECK(physics::valid(physics::create({.x = 0, .y = 0, .points = line, .point_count = 3})));
    physics::clear();
}

NETHER_TEST(characters_push_physics_bodies) {
    floor_at(400);
    const Body crate = physics::create({.kind = Kind::Physics, .x = 140, .y = 368, .w = 32, .h = 32, .friction = 0.2f});
    const Body p     = character(100, 376);
    run(10);
    const f32 x0 = physics::position(crate).x;
    for (int i = 0; i < 60; ++i) {
        physics::move(p, {3, 1});
        physics::step(kDt);
    }
    CHECK(physics::position(crate).x > x0 + 40);
    physics::clear();
}

NETHER_TEST(handles_are_checked) {
    const Body a = physics::create({.x = 0, .y = 0, .w = 10, .h = 10});
    physics::destroy(a);
    CHECK(!physics::valid(a));
    physics::destroy(a);  // twice: no-op
    CHECK(physics::position(a).x == 0.0f);
    CHECK(physics::move(a, {5, 5}).moved.x == 0.0f);
    const Body b = physics::create({.x = 0, .y = 0, .w = 10, .h = 10});  // reuses the slot
    CHECK(physics::valid(b));
    CHECK(!physics::valid(a));
    CHECK(physics::body_count() == 1);
    CHECK(!physics::valid(Body{12345}));
    physics::clear();
    CHECK(physics::body_count() == 0);
}

NETHER_TEST(the_world_frees_everything) {
    const i64 before = mem::live_allocations();
    floor_at(400);
    for (int i = 0; i < 50; ++i) physics::create({.kind = Kind::Physics, .x = f32(i * 20), .y = 0, .w = 16, .h = 16});
    run(30);
    CHECK(mem::live_allocations() > before);  // Box2D allocates through nether::mem
    physics::clear();
    CHECK(mem::live_allocations() == before);
}

int main() { return nether_test::run_all(); }
