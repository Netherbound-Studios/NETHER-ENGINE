// nether.physics: collision and physics (nether::physics) for scripts.
//
// The C functions below take and return numeric handles. Scripts never see them:
// they are handed to physics.luau (embedded), which builds the friendly API (body
// objects with fields and methods, on_hit/on_leave callbacks) and becomes
// nether.physics. lua::tick() runs its step function after nether.tick().

#include "lua_internal.h"

#include "nether/core/log.h"
#include "nether/physics/physics.h"
#include "nether_physics_luau.h"  // physics.luau, embedded

namespace nether::lua {
namespace {

int g_step_ref = LUA_NOREF;  // physics.luau's step(dt), in the registry

physics::Body arg_body(lua_State* L, int i) { return {detail::arg_handle(L, i)}; }

// A tag argument (string) copied out before anything else can error: lua_tostring's
// pointer is only valid while the string is on the stack, which it is here.
const char* opt_tag(lua_State* L, int i) { return lua_isnoneornil(L, i) ? nullptr : luaL_checkstring(L, i); }

void field_string(lua_State* L, int t, const char* key, char* out, usize size) {
    lua_getfield(L, t, key);
    if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(out, lua_tostring(L, -1), size);
    lua_pop(L, 1);
}

bool has_field(lua_State* L, int t, const char* key) {
    lua_getfield(L, t, key);
    const bool present = !lua_isnil(L, -1);
    lua_pop(L, 1);
    return present;
}

// create{kind, x, y, w, h, r, angle, sensor, one_way, fixed_rotation, friction,
//        bounce, density, gravity_scale, tag} -> handle (validated by physics.luau)
int c_create(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    char kind[16] = "static";
    char tag[32]  = "";
    field_string(L, 1, "kind", kind, sizeof(kind));
    field_string(L, 1, "tag", tag, sizeof(tag));
    physics::BodyDef def;
    def.kind = SDL_strcmp(kind, "character") == 0 ? physics::Kind::Character
             : SDL_strcmp(kind, "physics") == 0   ? physics::Kind::Physics
                                                  : physics::Kind::Static;
    def.x = detail::field_f32(L, 1, "x", 0.0f);
    def.y = detail::field_f32(L, 1, "y", 0.0f);
    Vec2 points[physics::kMaxPolygonPoints];
    lua_getfield(L, 1, "points");
    if (lua_istable(L, -1)) {  // {x1, y1, x2, y2, ...}
        const int n = static_cast<int>(lua_objlen(L, -1)) / 2;
        for (int i = 0; i < n && i < static_cast<int>(physics::kMaxPolygonPoints); ++i) {
            lua_rawgeti(L, -1, i * 2 + 1);
            lua_rawgeti(L, -2, i * 2 + 2);
            points[i] = {static_cast<f32>(lua_tonumber(L, -2)), static_cast<f32>(lua_tonumber(L, -1))};
            lua_pop(L, 2);
            def.point_count = static_cast<u32>(i + 1);
        }
        def.shape  = physics::Shape::Polygon;
        def.points = points;
    }
    lua_pop(L, 1);
    if (def.shape == physics::Shape::Polygon) {
        // w/h come from the points
    } else if (has_field(L, 1, "r")) {
        def.shape = physics::Shape::Circle;
        def.w = def.h = detail::field_f32(L, 1, "r", 8.0f) * 2.0f;
    } else {
        def.w = detail::field_f32(L, 1, "w", 16.0f);
        def.h = detail::field_f32(L, 1, "h", 16.0f);
    }
    def.angle          = detail::field_f32(L, 1, "angle", 0.0f);
    def.sensor         = detail::field_bool(L, 1, "sensor", false);
    def.one_way        = detail::field_bool(L, 1, "one_way", false);
    def.fixed_rotation = detail::field_bool(L, 1, "fixed_rotation", false);
    def.friction       = detail::field_f32(L, 1, "friction", 0.6f);
    def.bounce         = detail::field_f32(L, 1, "bounce", 0.0f);
    def.density        = detail::field_f32(L, 1, "density", 1.0f);
    def.gravity_scale  = detail::field_f32(L, 1, "gravity_scale", 1.0f);
    def.step           = detail::field_f32(L, 1, "step", -1.0f);
    def.tag            = tag[0] ? tag : nullptr;
    lua_pushnumber(L, physics::create(def).id);
    return 1;
}

int c_destroy(lua_State* L) {
    physics::destroy(arg_body(L, 1));
    return 0;
}

int c_valid(lua_State* L) {
    lua_pushboolean(L, physics::valid(arg_body(L, 1)));
    return 1;
}

int c_position(lua_State* L) {
    const Vec2 p = physics::position(arg_body(L, 1));
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.y);
    return 2;
}

int c_set_position(lua_State* L) {
    physics::set_position(arg_body(L, 1), {detail::arg_f32(L, 2), detail::arg_f32(L, 3)});
    return 0;
}

int c_center(lua_State* L) {
    const Vec2 p = physics::center(arg_body(L, 1));
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.y);
    return 2;
}

int c_size(lua_State* L) {
    const Vec2 s = physics::size(arg_body(L, 1));
    lua_pushnumber(L, s.x);
    lua_pushnumber(L, s.y);
    return 2;
}

int c_kind(lua_State* L) {
    static const char* const kKinds[] = {"static", "character", "physics"};
    lua_pushstring(L, kKinds[static_cast<int>(physics::kind(arg_body(L, 1)))]);
    return 1;
}

int c_tag(lua_State* L) {
    const char* tag = physics::tag(arg_body(L, 1));
    if (tag[0]) lua_pushstring(L, tag);
    else lua_pushnil(L);
    return 1;
}

int c_angle(lua_State* L) {
    lua_pushnumber(L, physics::angle(arg_body(L, 1)));
    return 1;
}

int c_set_angle(lua_State* L) {
    physics::set_angle(arg_body(L, 1), detail::arg_f32(L, 2));
    return 0;
}

int c_velocity(lua_State* L) {
    const Vec2 v = physics::velocity(arg_body(L, 1));
    lua_pushnumber(L, v.x);
    lua_pushnumber(L, v.y);
    return 2;
}

int c_set_velocity(lua_State* L) {
    physics::set_velocity(arg_body(L, 1), {detail::arg_f32(L, 2), detail::arg_f32(L, 3)});
    return 0;
}

int c_spin(lua_State* L) {
    lua_pushnumber(L, physics::angular_velocity(arg_body(L, 1)));
    return 1;
}

int c_set_spin(lua_State* L) {
    physics::set_angular_velocity(arg_body(L, 1), detail::arg_f32(L, 2));
    return 0;
}

int c_impulse(lua_State* L) {
    physics::apply_impulse(arg_body(L, 1), {detail::arg_f32(L, 2), detail::arg_f32(L, 3)});
    return 0;
}

int c_force(lua_State* L) {
    physics::apply_force(arg_body(L, 1), {detail::arg_f32(L, 2), detail::arg_f32(L, 3)});
    return 0;
}

int c_mass(lua_State* L) {
    lua_pushnumber(L, physics::mass(arg_body(L, 1)));
    return 1;
}

int c_ignore(lua_State* L) {
    physics::ignore(arg_body(L, 1), luaL_checkstring(L, 2));
    return 0;
}

int push_move(lua_State* L, const physics::MoveResult& r) {
    lua_pushnumber(L, r.moved.x);
    lua_pushnumber(L, r.moved.y);
    lua_pushboolean(L, r.on_ground);
    lua_pushboolean(L, r.on_wall);
    lua_pushboolean(L, r.on_ceiling);
    return 5;
}

int c_move(lua_State* L) {
    const physics::Body body = arg_body(L, 1);
    const Vec2          d    = {detail::opt_f32(L, 2, 0.0), detail::opt_f32(L, 3, 0.0)};
    return push_move(L, physics::move(body, d));
}

int c_last_move(lua_State* L) { return push_move(L, physics::last_move(arg_body(L, 1))); }

int c_step(lua_State* L) {
    physics::step(detail::arg_f32(L, 1));
    return 0;
}

// contacts() -> {self, other, began, self, other, began, ...}
int c_contacts(lua_State* L) {
    const Array<physics::Contact>& list = physics::contacts();
    lua_createtable(L, static_cast<int>(list.size() * 3), 0);
    for (u32 i = 0; i < list.size(); ++i) {
        lua_pushnumber(L, list[i].self.id);
        lua_rawseti(L, -2, static_cast<int>(i * 3 + 1));
        lua_pushnumber(L, list[i].other.id);
        lua_rawseti(L, -2, static_cast<int>(i * 3 + 2));
        lua_pushboolean(L, list[i].began);
        lua_rawseti(L, -2, static_cast<int>(i * 3 + 3));
    }
    return 1;
}

int c_touching(lua_State* L) {
    lua_pushboolean(L, physics::touching(arg_body(L, 1), arg_body(L, 2)));
    return 1;
}

int c_touching_tag(lua_State* L) {
    lua_pushboolean(L, physics::touching_tag(arg_body(L, 1), luaL_checkstring(L, 2)));
    return 1;
}

int push_bodies(lua_State* L, const physics::Body* bodies, u32 count) {
    lua_createtable(L, static_cast<int>(count), 0);
    for (u32 i = 0; i < count; ++i) {
        lua_pushnumber(L, bodies[i].id);
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}

constexpr u32 kMaxResults = 256;

int c_touching_list(lua_State* L) {
    physics::Body out[kMaxResults];
    const u32     n = physics::touching_list(arg_body(L, 1), out, kMaxResults);
    return push_bodies(L, out, n);
}

// raycast(x1, y1, x2, y2, tag?) -> handle, x, y, nx, ny, fraction (handle 0: no hit)
int c_raycast(lua_State* L) {
    const Vec2          from = {detail::arg_f32(L, 1), detail::arg_f32(L, 2)};
    const Vec2          to   = {detail::arg_f32(L, 3), detail::arg_f32(L, 4)};
    const physics::RayHit hit = physics::raycast(from, to, opt_tag(L, 5));
    lua_pushnumber(L, hit.body.id);
    lua_pushnumber(L, hit.point.x);
    lua_pushnumber(L, hit.point.y);
    lua_pushnumber(L, hit.normal.x);
    lua_pushnumber(L, hit.normal.y);
    lua_pushnumber(L, hit.fraction);
    return 6;
}

int c_query_rect(lua_State* L) {
    const f32     x = detail::arg_f32(L, 1), y = detail::arg_f32(L, 2);
    const f32     w = detail::arg_f32(L, 3), h = detail::arg_f32(L, 4);
    const char*   tag = opt_tag(L, 5);
    physics::Body out[kMaxResults];
    return push_bodies(L, out, physics::query_rect(x, y, w, h, out, kMaxResults, tag));
}

int c_query_point(lua_State* L) {
    const Vec2    p   = {detail::arg_f32(L, 1), detail::arg_f32(L, 2)};
    const char*   tag = opt_tag(L, 3);
    physics::Body out[kMaxResults];
    return push_bodies(L, out, physics::query_point(p, out, kMaxResults, tag));
}

int c_set_gravity(lua_State* L) {
    physics::set_gravity({detail::arg_f32(L, 1), detail::arg_f32(L, 2)});
    return 0;
}

int c_gravity(lua_State* L) {
    const Vec2 g = physics::gravity();
    lua_pushnumber(L, g.x);
    lua_pushnumber(L, g.y);
    return 2;
}

int c_set_scale(lua_State* L) {
    physics::set_pixels_per_meter(detail::arg_f32(L, 1));
    return 0;
}

int c_draw_body(lua_State* L) {
    physics::draw_body(arg_body(L, 1), detail::arg_color(L, 2, gfx::kWhite));
    return 0;
}

int c_draw_debug(lua_State*) {
    physics::draw_debug();
    return 0;
}

int c_clear(lua_State*) {
    physics::clear();
    return 0;
}

int c_count(lua_State* L) {
    lua_pushnumber(L, physics::body_count());
    return 1;
}

}  // namespace

namespace detail {

void open_physics(lua_State* L) {
    static const Function kFunctions[] = {
        {"create", c_create},
        {"destroy", c_destroy},
        {"valid", c_valid},
        {"position", c_position},
        {"set_position", c_set_position},
        {"center", c_center},
        {"size", c_size},
        {"kind", c_kind},
        {"tag", c_tag},
        {"angle", c_angle},
        {"set_angle", c_set_angle},
        {"velocity", c_velocity},
        {"set_velocity", c_set_velocity},
        {"spin", c_spin},
        {"set_spin", c_set_spin},
        {"impulse", c_impulse},
        {"force", c_force},
        {"mass", c_mass},
        {"ignore", c_ignore},
        {"move", c_move},
        {"last_move", c_last_move},
        {"step", c_step},
        {"contacts", c_contacts},
        {"touching", c_touching},
        {"touching_tag", c_touching_tag},
        {"touching_list", c_touching_list},
        {"raycast", c_raycast},
        {"query_rect", c_query_rect},
        {"query_point", c_query_point},
        {"set_gravity", c_set_gravity},
        {"gravity", c_gravity},
        {"set_scale", c_set_scale},
        {"draw_body", c_draw_body},
        {"draw_debug", c_draw_debug},
        {"clear", c_clear},
        {"count", c_count},
        {nullptr, nullptr},
    };
    if (load_chunk(L, nether_physics_luau, nether_physics_luau_size, "nether/physics.luau") != 0) {
        NETHER_ERROR("lua: physics.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    push_library(L, kFunctions);
    lua_getglobal(L, "nether");
    lua_getfield(L, -1, "graphics");
    lua_remove(L, -2);
    // physics.luau(c, graphics) -> module, step
    if (lua_pcall(L, 2, 2, 0) != LUA_OK) {
        NETHER_ERROR("lua: physics.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    g_step_ref = lua_ref(L, -1);
    lua_pop(L, 1);
    lua_getglobal(L, "nether");
    lua_insert(L, -2);
    lua_setfield(L, -2, "physics");
    lua_pop(L, 1);
}

bool push_physics_step(lua_State* L) {
    if (g_step_ref == LUA_NOREF || physics::body_count() == 0) return false;  // nothing to simulate
    lua_getref(L, g_step_ref);
    return true;
}

void release_physics() {
    g_step_ref = LUA_NOREF;  // the VM (and the reference) is gone
    physics::clear();
}

}  // namespace detail
}  // namespace nether::lua
