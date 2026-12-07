// nether::physics on Box2D v3 (see physics.h). Pixels and y-down outside,
// meters inside (pixels / g.ppm). Box2D allocates through nether::mem.
//
// Who reports touching:
//   - pairs involving a character: an overlap query around each character after
//     every step (kinematic bodies get no contacts with static ones in Box2D);
//   - everything else: Box2D's contact events (solid) and sensor events.
// Either way, touching pairs live in g.touching (one entry per direction) and
// changes are appended to g.contacts.

#include "nether/physics/physics.h"

#include "nether/core/log.h"
#include "nether/core/memory.h"
#include "nether/gfx/draw.h"

#include <box2d/box2d.h>

namespace nether::physics {
namespace {

constexpr u32 kMaxTags = 64;  // bit 0: untagged

struct Slot {
    b2BodyId   body{};
    b2ShapeId  shape{};
    Kind       kind       = Kind::Static;
    Shape      shape_kind = Shape::Box;
    f32        w = 0, h = 0;  // pixels
    u8         tag        = 0;
    u64        ignores    = 0;  // tag bits
    bool       one_way    = false;
    bool       sensor     = false;
    f32        step_m     = 0;  // characters: highest ledge climbed, meters
    Vec2       points[kMaxPolygonPoints];  // polygons: pixels from the center
    u32        point_count = 0;
    MoveResult last;
    u16        generation = 1;
    bool       used       = false;
};

struct Pair {
    u32 self, other;  // body handle ids
};

struct World {
    b2WorldId   id{};
    bool        exists      = false;
    bool        any_one_way = false;
    f32         ppm         = 32.0f;
    Vec2        gravity     = {0.0f, 980.0f};
    f32         last_dt     = 1.0f / 60.0f;
    Array<Slot> slots;
    Array<u32>  free;
    Array<Pair> touching;       // current, both directions
    Array<Pair> character_now;  // scratch: this step's character pairs (self = the character)
    Array<Pair> character_prev;
    Array<Contact> contacts;    // changes from the latest step
    char        tags[kMaxTags][32] = {};
    u32         tag_count = 1;
};
World g;

// ---- conversions

b2Vec2 to_m(Vec2 px) { return {px.x / g.ppm, px.y / g.ppm}; }
Vec2   to_px(b2Vec2 m) { return {m.x * g.ppm, m.y * g.ppm}; }

// ---- handles

Slot* slot_of(Body body) {
    const u32 index = body.id & 0xFFFF;
    if (index == 0 || index > g.slots.size()) return nullptr;
    Slot& s = g.slots[index - 1];
    if (!s.used || s.generation != (body.id >> 16)) return nullptr;
    return &s;
}

u32 handle_of(const Slot& s) { return (static_cast<u32>(s.generation) << 16) | static_cast<u32>(&s - g.slots.data() + 1); }

Body body_of_shape(b2ShapeId shape) {
    if (!b2Shape_IsValid(shape)) return {};
    const b2BodyId body = b2Shape_GetBody(shape);
    const u32      id   = static_cast<u32>(reinterpret_cast<uintptr_t>(b2Body_GetUserData(body)));
    return slot_of({id}) ? Body{id} : Body{};
}

// ---- tags and filters

u8 tag_index(const char* name, bool create) {
    if (!name || !*name) return 0;
    for (u32 i = 1; i < g.tag_count; ++i) {
        if (SDL_strcmp(g.tags[i], name) == 0) return static_cast<u8>(i);
    }
    if (!create) return 0xFF;  // unknown tag: matches nothing
    if (g.tag_count == kMaxTags) {
        NETHER_WARN("physics: more than %u tags; '%s' is treated as untagged", kMaxTags - 1, name);
        return 0;
    }
    SDL_strlcpy(g.tags[g.tag_count], name, sizeof(g.tags[0]));
    return static_cast<u8>(g.tag_count++);
}

b2Filter filter_of(const Slot& s) {
    b2Filter f     = b2DefaultFilter();
    f.categoryBits = 1ull << s.tag;
    f.maskBits     = ~s.ignores;
    return f;
}

// Query filter for "bodies with this tag" (null = all).
bool tag_query(const char* tag, b2QueryFilter& out) {
    out = b2DefaultQueryFilter();
    out.categoryBits = ~0ull;
    if (!tag) {
        out.maskBits = ~0ull;
        return true;
    }
    const u8 t = tag_index(tag, false);
    if (t == 0xFF) return false;
    out.maskBits = 1ull << t;
    return true;
}

// ---- touching pairs

bool has_pair(const Array<Pair>& pairs, u32 self, u32 other) {
    for (const Pair& p : pairs) {
        if (p.self == self && p.other == other) return true;
    }
    return false;
}

void remove_pair(Array<Pair>& pairs, u32 self, u32 other) {
    for (u32 i = 0; i < pairs.size(); ++i) {
        if (pairs[i].self == self && pairs[i].other == other) {
            pairs[i] = pairs.back();
            pairs.pop();
            return;
        }
    }
}

// Both directions, with contact changes.
void begin_touch(u32 a, u32 b) {
    if (a == b || has_pair(g.touching, a, b)) return;
    g.touching.push({a, b});
    g.touching.push({b, a});
    g.contacts.push({{a}, {b}, true});
    g.contacts.push({{b}, {a}, true});
}

void end_touch(u32 a, u32 b) {
    if (!has_pair(g.touching, a, b)) return;
    remove_pair(g.touching, a, b);
    remove_pair(g.touching, b, a);
    g.contacts.push({{a}, {b}, false});
    g.contacts.push({{b}, {a}, false});
}

// ---- Box2D glue

void* b2_alloc(size_t size, int alignment) { return mem::alloc(size, static_cast<usize>(alignment)); }
void  b2_free(void* p, size_t) { mem::free(p); }

// One-way platforms against physics bodies: keep the contact only when the other
// body is above the platform. The manifold normal points from A to B (y down).
bool one_way_allows(b2ShapeId a, b2ShapeId b, b2Vec2 normal) {
    const Slot* sa = slot_of(body_of_shape(a));
    const Slot* sb = slot_of(body_of_shape(b));
    if (sa && sa->one_way) return normal.y < -0.5f;  // B is above A
    if (sb && sb->one_way) return normal.y > 0.5f;   // A is above B
    return true;
}

void pre_solve(b2ShapeId a, b2ShapeId b, b2Manifold* manifold, void*) {
    if (!one_way_allows(a, b, manifold->normal)) manifold->pointCount = 0;
}

bool pre_continuous(b2ShapeId a, b2ShapeId b, b2Pos, b2Vec2 normal, void*) { return one_way_allows(a, b, normal); }

void ensure_world() {
    if (g.exists) return;
    b2SetAllocator(b2_alloc, b2_free);
    b2WorldDef def = b2DefaultWorldDef();
    def.gravity    = to_m(g.gravity);
    g.id           = b2CreateWorld(&def);
    g.exists       = true;
    b2World_SetPreSolveCallback(g.id, pre_solve, pre_continuous, nullptr);
}

b2ShapeProxy proxy_of(const Slot& s, f32 grow_m, b2Rot rotation) {
    if (s.shape_kind == Shape::Circle) {
        const b2Vec2 c = {0, 0};
        return b2MakeProxy(&c, 1, s.w * 0.5f / g.ppm + grow_m);
    }
    const f32    hw = s.w * 0.5f / g.ppm, hh = s.h * 0.5f / g.ppm;
    const b2Vec2 local[4] = {{-hw, -hh}, {hw, -hh}, {hw, hh}, {-hw, hh}};
    b2Vec2       points[4];
    for (int i = 0; i < 4; ++i) points[i] = b2RotateVector(rotation, local[i]);
    return b2MakeProxy(points, 4, grow_m);
}

// ---- character movement

struct CastContext {
    const Slot* self;
    u32         self_id;
    b2Vec2      translation;
    f32         mover_bottom;  // meters, y down
    f32         best = 2.0f;
    b2ShapeId   shape{};
    b2Vec2      normal{};
};

f32 cast_callback(b2ShapeId shape, b2Pos, b2Vec2 normal, f32 fraction, void* context) {
    auto& c = *static_cast<CastContext*>(context);
    const Body other = body_of_shape(shape);
    if (other.id == 0 || other.id == c.self_id) return -1.0f;
    const Slot* s = slot_of(other);
    if (s->sensor || b2Shape_IsSensor(shape)) return -1.0f;
    // starting inside something: let the character move out of it
    if (fraction <= 0.0f && b2Dot(normal, c.translation) >= 0.0f) return -1.0f;
    if (s->one_way) {
        const f32 top = b2Body_GetPosition(s->body).y - s->h * 0.5f / g.ppm;
        const f32 tolerance = 2.0f / g.ppm;  // pixels the feet may already be below the top
        if (c.translation.y <= 0.0f || c.mover_bottom > top + tolerance || normal.y > -0.5f) return -1.0f;
    }
    if (fraction < c.best) {
        c.best   = fraction;
        c.shape  = shape;
        c.normal = normal;
    }
    return fraction;  // keep looking for closer hits
}

bool cast(const Slot& s, u32 self_id, b2Vec2 center, b2Vec2 translation, CastContext& out) {
    out              = {};
    out.self         = &s;
    out.self_id      = self_id;
    out.translation  = translation;
    out.mover_bottom = center.y + (s.shape_kind == Shape::Circle ? s.w : s.h) * 0.5f / g.ppm;
    const b2ShapeProxy proxy  = proxy_of(s, 0.0f, b2Body_GetRotation(s.body));
    b2QueryFilter      filter = b2DefaultQueryFilter();
    filter.categoryBits       = 1ull << s.tag;
    filter.maskBits           = ~s.ignores;
    b2World_CastShape(g.id, center, &proxy, translation, filter, cast_callback, &out);
    return out.best <= 1.0f;
}

void classify(Vec2 n, MoveResult& r) {
    if (n.y < -0.7f) r.on_ground = true;
    else if (n.y > 0.7f) r.on_ceiling = true;
    else if (n.x > 0.7f || n.x < -0.7f) r.on_wall = true;
}

// A physics body in the way gets at least the character's speed along the push.
void push(b2ShapeId shape, b2Vec2 blocked, b2Vec2 normal) {
    const Body  other = body_of_shape(shape);
    const Slot* s     = slot_of(other);
    if (!s || s->kind != Kind::Physics) return;
    const b2Vec2 dir     = {-normal.x, -normal.y};
    const f32    desired = b2Dot(blocked, dir) / (g.last_dt > 0 ? g.last_dt : 1.0f / 60.0f);
    const f32    current = b2Dot(b2Body_GetLinearVelocity(s->body), dir);
    if (desired <= current) return;
    const f32 impulse = b2Body_GetMass(s->body) * (desired - current);
    b2Body_ApplyLinearImpulseToCenter(s->body, {dir.x * impulse, dir.y * impulse}, true);
}

// ---- character contact probe: what the character overlaps or rests against

// Gap a character keeps from what it stands on or walks into, in meters: above
// Box2D's linear slop (0.005) and inside its speculative distance (0.02), so
// shapes this close are still reported and resting contacts stay detected.
constexpr f32 kSkin = 0.008f;

struct Touch {
    b2ShapeId shape{};
    b2Vec2    normal{};  // world, pointing from the other shape toward the character
    f32       separation = 0;  // meters, negative = overlapping
};

struct ProbeContext {
    const Slot* self;
    u32         self_id;
    b2Vec2      center;        // the character's center for this probe
    Touch       touches[16];
    int         count = 0;
};

// Separation and normal between the character (at ctx.center) and another shape.
bool contact_with(const ProbeContext& ctx, b2ShapeId other, Touch& out) {
    const b2WorldTransform xo = b2Body_GetTransform(b2Shape_GetBody(other));
    const b2WorldTransform xc = {ctx.center, b2Body_GetRotation(ctx.self->body)};
    const bool             other_circle = b2Shape_GetType(other) == b2_circleShape;
    const bool             self_circle  = ctx.self->shape_kind == Shape::Circle;
    const b2Polygon        self_poly    = b2MakeBox(ctx.self->w * 0.5f / g.ppm, ctx.self->h * 0.5f / g.ppm);
    const b2Circle         self_c       = {{0, 0}, ctx.self->w * 0.5f / g.ppm};
    b2LocalManifold        m;
    b2Rot                  frame;  // rotation of the manifold's frame A
    bool                   flip = false;  // frame A is the character: the normal points the wrong way
    if (!other_circle) {
        const b2Polygon poly = b2Shape_GetPolygon(other);
        const b2Transform xf = b2InvMulWorldTransforms(xo, xc);
        m     = self_circle ? b2CollidePolygonAndCircle(&poly, &self_c, xf) : b2CollidePolygons(&poly, &self_poly, xf);
        frame = xo.q;
    } else if (!self_circle) {
        const b2Circle    circle = b2Shape_GetCircle(other);
        const b2Transform xf     = b2InvMulWorldTransforms(xc, xo);
        m     = b2CollidePolygonAndCircle(&self_poly, &circle, xf);
        frame = xc.q;
        flip  = true;
    } else {
        const b2Circle    circle = b2Shape_GetCircle(other);
        const b2Transform xf     = b2InvMulWorldTransforms(xo, xc);
        m     = b2CollideCircles(&circle, &self_c, xf);
        frame = xo.q;
    }
    if (m.pointCount == 0) return false;
    b2Vec2 n = b2RotateVector(frame, m.normal);
    if (flip) n = {-n.x, -n.y};
    f32 sep = m.points[0].separation;
    if (m.pointCount > 1 && m.points[1].separation < sep) sep = m.points[1].separation;
    out = {other, n, sep};
    return true;
}

// One-way platforms count only from above: the character's feet near the top.
bool one_way_blocks(const Slot& platform, const ProbeContext& ctx, b2Vec2 normal) {
    if (normal.y > -0.5f) return false;
    const f32 top  = b2Body_GetPosition(platform.body).y - platform.h * 0.5f / g.ppm;
    const f32 feet = ctx.center.y + (ctx.self->shape_kind == Shape::Circle ? ctx.self->w : ctx.self->h) * 0.5f / g.ppm;
    return feet <= top + SDL_max(4.0f / g.ppm, kSkin * 4.0f);
}

bool probe_callback(b2ShapeId shape, void* context) {
    auto&      ctx   = *static_cast<ProbeContext*>(context);
    const Body other = body_of_shape(shape);
    if (other.id == 0 || other.id == ctx.self_id || ctx.count == 16) return true;
    const Slot* s = slot_of(other);
    if (s->sensor || b2Shape_IsSensor(shape)) return true;
    Touch t;
    if (!contact_with(ctx, shape, t)) return true;
    if (s->one_way && !one_way_blocks(*s, ctx, t.normal)) return true;
    ctx.touches[ctx.count++] = t;
    return true;
}

// Fills ctx with the solid shapes within `reach` meters of the character at `center`.
void probe(const Slot& s, u32 self_id, b2Vec2 center, f32 reach, ProbeContext& ctx) {
    ctx         = {};
    ctx.self    = &s;
    ctx.self_id = self_id;
    ctx.center  = center;
    const b2ShapeProxy proxy  = proxy_of(s, reach, b2Body_GetRotation(s.body));
    b2QueryFilter      filter = b2DefaultQueryFilter();
    filter.categoryBits       = 1ull << s.tag;
    filter.maskBits           = ~s.ignores;
    b2World_OverlapShape(g.id, center, &proxy, filter, probe_callback, &ctx);
}

// ---- touching for characters

struct OverlapContext {
    u32 self_id;
    bool character;
};

bool overlap_callback(b2ShapeId shape, void* context) {
    const auto& c     = *static_cast<OverlapContext*>(context);
    const Body  other = body_of_shape(shape);
    if (other.id == 0 || other.id == c.self_id) return true;
    const Slot* s = slot_of(other);
    // a pair of characters: the one with the lower id records it
    if (s->kind == Kind::Character && other.id < c.self_id) return true;
    if (!has_pair(g.character_now, c.self_id, other.id)) g.character_now.push({c.self_id, other.id});
    return true;
}

void update_character_touching() {
    g.character_now.clear();
    const f32 skin = 1.0f / g.ppm;  // a pixel: resting against a wall counts as touching
    for (Slot& s : g.slots) {
        if (!s.used || s.kind != Kind::Character) continue;
        OverlapContext     ctx{handle_of(s), true};
        const b2ShapeProxy proxy  = proxy_of(s, skin, b2Body_GetRotation(s.body));
        b2QueryFilter      filter = b2DefaultQueryFilter();
        filter.categoryBits       = 1ull << s.tag;
        filter.maskBits           = ~s.ignores;
        b2World_OverlapShape(g.id, b2Body_GetPosition(s.body), &proxy, filter, overlap_callback, &ctx);
    }
    for (const Pair& p : g.character_now) {
        if (!has_pair(g.character_prev, p.self, p.other)) begin_touch(p.self, p.other);
    }
    for (const Pair& p : g.character_prev) {
        if (!has_pair(g.character_now, p.self, p.other)) end_touch(p.self, p.other);
    }
    g.character_prev.clear();
    for (const Pair& p : g.character_now) g.character_prev.push(p);
}

bool involves_character(Body a, Body b) {
    const Slot* sa = slot_of(a);
    const Slot* sb = slot_of(b);
    return (sa && sa->kind == Kind::Character) || (sb && sb->kind == Kind::Character);
}

// ---- drawing

void box_corners(const Slot& s, Vec2 out[4]) {
    const b2Vec2 c  = b2Body_GetPosition(s.body);
    const b2Rot  q  = b2Body_GetRotation(s.body);
    const f32    hw = s.w * 0.5f / g.ppm, hh = s.h * 0.5f / g.ppm;
    const b2Vec2 local[4] = {{-hw, -hh}, {hw, -hh}, {hw, hh}, {-hw, hh}};
    for (int i = 0; i < 4; ++i) out[i] = to_px(b2Add(c, b2RotateVector(q, local[i])));
}

}  // namespace

// ---- world

void set_gravity(Vec2 gravity) {
    g.gravity = gravity;
    if (g.exists) b2World_SetGravity(g.id, to_m(gravity));
}

Vec2 gravity() { return g.gravity; }

void set_pixels_per_meter(f32 pixels) {
    if (g.exists && body_count() > 0) {
        NETHER_WARN("physics: set_pixels_per_meter after bodies exist is ignored");
        return;
    }
    g.ppm = pixels > 0.01f ? pixels : 32.0f;
    if (g.exists) b2World_SetGravity(g.id, to_m(g.gravity));
}

Body create(const BodyDef& def) {
    ensure_world();
    u32 index;
    if (!g.free.empty()) {
        index = g.free.back();
        g.free.pop();
    } else {
        if (g.slots.size() >= 0xFFFF) {
            NETHER_ERROR("physics: too many bodies");
            return {};
        }
        index = g.slots.size();
        g.slots.push({});
    }
    Slot& s      = g.slots[index];
    s.used       = true;
    s.kind       = def.kind;
    s.shape_kind = def.points && def.point_count > 0 ? Shape::Polygon : def.shape;  // points mean a polygon
    s.w          = def.w > 0.01f ? def.w : 0.01f;
    s.h          = s.shape_kind == Shape::Circle ? s.w : (def.h > 0.01f ? def.h : 0.01f);
    s.point_count = 0;
    Vec2 origin   = {def.x, def.y};  // top-left of the bounds
    if (s.shape_kind == Shape::Polygon) {
        // bounds of the points: the body sits at their center
        const u32 n = def.points ? SDL_min(def.point_count, kMaxPolygonPoints) : 0;
        Vec2      lo = {1e30f, 1e30f}, hi = {-1e30f, -1e30f};
        for (u32 i = 0; i < n; ++i) {
            lo = {SDL_min(lo.x, def.points[i].x), SDL_min(lo.y, def.points[i].y)};
            hi = {SDL_max(hi.x, def.points[i].x), SDL_max(hi.y, def.points[i].y)};
        }
        if (n < 3 || def.kind == Kind::Character) {  // characters are boxes or circles
            if (n >= 3) NETHER_WARN("physics: a character can't be a polygon; using its bounds as a box");
            s.shape_kind = Shape::Box;
            if (n >= 3) {
                s.w    = SDL_max(hi.x - lo.x, 0.01f);
                s.h    = SDL_max(hi.y - lo.y, 0.01f);
                origin = {def.x + lo.x, def.y + lo.y};
            }
        } else {
            s.w        = SDL_max(hi.x - lo.x, 0.01f);
            s.h        = SDL_max(hi.y - lo.y, 0.01f);
            origin     = {def.x + lo.x, def.y + lo.y};
            const Vec2 mid = {(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f};
            for (u32 i = 0; i < n; ++i) s.points[i] = def.points[i] - mid;
            s.point_count = n;
        }
    }
    s.tag        = tag_index(def.tag, true);
    s.ignores    = 0;
    s.one_way    = def.one_way;
    s.sensor     = def.sensor;
    s.step_m     = (def.step < 0.0f ? s.h * 0.3f : def.step) / g.ppm;
    s.last       = {};
    const u32 id = handle_of(s);

    b2BodyDef bd           = b2DefaultBodyDef();
    bd.type                = def.kind == Kind::Physics ? b2_dynamicBody : def.kind == Kind::Character ? b2_kinematicBody : b2_staticBody;
    bd.position            = to_m({origin.x + s.w * 0.5f, origin.y + s.h * 0.5f});
    bd.rotation            = b2MakeRot(def.angle);
    bd.gravityScale        = def.gravity_scale;
    bd.motionLocks.angularZ = def.fixed_rotation;
    bd.userData            = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
    s.body                 = b2CreateBody(g.id, &bd);

    b2ShapeDef sd           = b2DefaultShapeDef();
    sd.density              = def.density;
    sd.material.friction    = def.friction;
    sd.material.restitution = def.bounce;
    sd.isSensor             = def.sensor;
    sd.enableSensorEvents   = true;
    sd.enableContactEvents  = def.kind == Kind::Physics;
    sd.enablePreSolveEvents = def.kind == Kind::Physics && g.any_one_way;
    sd.filter               = filter_of(s);
    if (s.shape_kind == Shape::Polygon) {
        b2Vec2 pts[kMaxPolygonPoints];
        for (u32 i = 0; i < s.point_count; ++i) pts[i] = to_m(s.points[i]);
        const b2Hull hull = b2ComputeHull(pts, static_cast<int>(s.point_count));
        if (hull.count >= 3) {
            const b2Polygon poly = b2MakePolygon(&hull, 0.0f);
            s.shape              = b2CreatePolygonShape(s.body, &sd, &poly);
            // keep the hull's points for drawing (welded/ordered)
            s.point_count = static_cast<u32>(hull.count);
            for (int i = 0; i < hull.count; ++i) s.points[i] = to_px(hull.points[i]);
        } else {
            NETHER_WARN("physics: polygon points are degenerate (a line or a dot); using a box");
            s.shape_kind        = Shape::Box;
            s.point_count       = 0;
            const b2Polygon box = b2MakeBox(s.w * 0.5f / g.ppm, s.h * 0.5f / g.ppm);
            s.shape             = b2CreatePolygonShape(s.body, &sd, &box);
        }
    } else if (s.shape_kind == Shape::Circle) {
        const b2Circle circle = {{0, 0}, s.w * 0.5f / g.ppm};
        s.shape               = b2CreateCircleShape(s.body, &sd, &circle);
    } else {
        const b2Polygon box = b2MakeBox(s.w * 0.5f / g.ppm, s.h * 0.5f / g.ppm);
        s.shape             = b2CreatePolygonShape(s.body, &sd, &box);
    }

    // the first one-way platform: physics bodies need pre-solve to pass through it
    if (def.one_way && !g.any_one_way) {
        g.any_one_way = true;
        for (Slot& other : g.slots) {
            if (other.used && other.kind == Kind::Physics) b2Shape_EnablePreSolveEvents(other.shape, true);
        }
    }
    return {id};
}

void destroy(Body body) {
    Slot* s = slot_of(body);
    if (!s) return;
    // forget its pairs without contact events: it's gone
    for (u32 i = 0; i < g.touching.size();) {
        if (g.touching[i].self == body.id || g.touching[i].other == body.id) {
            g.touching[i] = g.touching.back();
            g.touching.pop();
        } else {
            ++i;
        }
    }
    for (u32 i = 0; i < g.character_prev.size();) {
        if (g.character_prev[i].self == body.id || g.character_prev[i].other == body.id) {
            g.character_prev[i] = g.character_prev.back();
            g.character_prev.pop();
        } else {
            ++i;
        }
    }
    b2DestroyBody(s->body);
    s->used       = false;
    s->generation = static_cast<u16>(s->generation == 0xFFFF ? 1 : s->generation + 1);
    g.free.push((body.id & 0xFFFF) - 1);
}

bool valid(Body body) { return slot_of(body) != nullptr; }

void clear() {
    if (g.exists) b2DestroyWorld(g.id);
    const f32  ppm     = g.ppm;
    const Vec2 gravity = g.gravity;
    g.slots.reset();
    g.free.reset();
    g.touching.reset();
    g.character_now.reset();
    g.character_prev.reset();
    g.contacts.reset();
    g         = World();
    g.ppm     = ppm;
    g.gravity = gravity;
}

u32 body_count() {
    u32 n = 0;
    for (const Slot& s : g.slots) n += s.used ? 1 : 0;
    return n;
}

// ---- body state

Kind kind(Body body) {
    const Slot* s = slot_of(body);
    return s ? s->kind : Kind::Static;
}

const char* tag(Body body) {
    const Slot* s = slot_of(body);
    return s && s->tag ? g.tags[s->tag] : "";
}

Vec2 center(Body body) {
    const Slot* s = slot_of(body);
    return s ? to_px(b2Body_GetPosition(s->body)) : Vec2{};
}

Vec2 position(Body body) {
    const Slot* s = slot_of(body);
    if (!s) return {};
    const Vec2 c = to_px(b2Body_GetPosition(s->body));
    return {c.x - s->w * 0.5f, c.y - s->h * 0.5f};
}

Vec2 size(Body body) {
    const Slot* s = slot_of(body);
    return s ? Vec2{s->w, s->h} : Vec2{};
}

f32 angle(Body body) {
    const Slot* s = slot_of(body);
    return s ? b2Rot_GetAngle(b2Body_GetRotation(s->body)) : 0.0f;
}

void set_position(Body body, Vec2 top_left) {
    Slot* s = slot_of(body);
    if (!s) return;
    b2Body_SetTransform(s->body, to_m({top_left.x + s->w * 0.5f, top_left.y + s->h * 0.5f}), b2Body_GetRotation(s->body));
    b2Body_SetAwake(s->body, true);
}

void set_angle(Body body, f32 radians) {
    Slot* s = slot_of(body);
    if (!s) return;
    b2Body_SetTransform(s->body, b2Body_GetPosition(s->body), b2MakeRot(radians));
}

Vec2 velocity(Body body) {
    const Slot* s = slot_of(body);
    return s ? to_px(b2Body_GetLinearVelocity(s->body)) : Vec2{};
}

void set_velocity(Body body, Vec2 v) {
    Slot* s = slot_of(body);
    if (s && s->kind == Kind::Physics) b2Body_SetLinearVelocity(s->body, to_m(v));
}

f32 angular_velocity(Body body) {
    const Slot* s = slot_of(body);
    return s ? b2Body_GetAngularVelocity(s->body) : 0.0f;
}

void set_angular_velocity(Body body, f32 v) {
    Slot* s = slot_of(body);
    if (s && s->kind == Kind::Physics) b2Body_SetAngularVelocity(s->body, v);
}

void apply_impulse(Body body, Vec2 impulse) {
    Slot* s = slot_of(body);
    if (s && s->kind == Kind::Physics) b2Body_ApplyLinearImpulseToCenter(s->body, to_m(impulse), true);
}

void apply_force(Body body, Vec2 force) {
    Slot* s = slot_of(body);
    if (s && s->kind == Kind::Physics) b2Body_ApplyForceToCenter(s->body, to_m(force), true);
}

f32 mass(Body body) {
    const Slot* s = slot_of(body);
    return s ? b2Body_GetMass(s->body) : 0.0f;
}

void ignore(Body body, const char* tag) {
    Slot* s = slot_of(body);
    if (!s || !tag) return;
    const u8 t = tag_index(tag, true);
    s->ignores |= 1ull << t;
    b2Shape_SetFilter(s->shape, filter_of(*s));
    // pairs it now ignores stop touching
    for (u32 i = 0; i < g.touching.size(); ++i) {
        const Pair p = g.touching[i];
        const Slot* o = slot_of({p.other});
        if (p.self == body.id && o && o->tag == t) {
            end_touch(p.self, p.other);
            i = static_cast<u32>(-1);  // restart: end_touch reorders
        }
    }
}

// ---- characters

// Walking into a low ledge: up by at most the step height, forward, and back down
// onto walkable ground. On success moves `c` and returns the horizontal distance
// covered (meters); 0 = the ledge is too high (or there's no room).
f32 try_step(const Slot& s, u32 self_id, b2Vec2& c, b2Vec2 dir_h, f32 len_h) {
    if (s.step_m <= 0.0f || len_h < 1e-5f) return 0.0f;
    CastContext hit;
    // up (a ceiling may leave less room)
    f32 up = s.step_m;
    if (cast(s, self_id, c, {0.0f, -(s.step_m + kSkin)}, hit)) up = SDL_clamp(hit.best * (s.step_m + kSkin) - kSkin, 0.0f, s.step_m);
    if (up < 1e-4f) return 0.0f;
    b2Vec2 p = {c.x, c.y - up};
    // forward
    f32 forward = len_h;
    if (cast(s, self_id, p, {dir_h.x * (len_h + kSkin), dir_h.y * (len_h + kSkin)}, hit)) {
        const f32 approach = -b2Dot(dir_h, hit.normal);
        const f32 back     = approach > 1e-3f ? kSkin / approach : len_h;
        forward            = SDL_clamp(hit.best * (len_h + kSkin) - back, 0.0f, len_h);
    }
    if (forward < 1e-4f) return 0.0f;
    p = b2MulAdd(p, forward, dir_h);
    // down: must land on walkable ground no lower than where it started
    const f32 reach = up + kSkin * 2.0f;
    if (!cast(s, self_id, p, {0.0f, reach}, hit) || hit.normal.y > -0.7f) return 0.0f;
    p.y += SDL_clamp(hit.best * reach - kSkin, 0.0f, up);
    c = p;
    return forward;
}

MoveResult move(Body character, Vec2 delta) {
    Slot* s = slot_of(character);
    if (!s || s->kind != Kind::Character) return {};
    const bool was_on_ground = s->last.on_ground;
    MoveResult result;
    b2Vec2       c         = b2Body_GetPosition(s->body);
    const b2Vec2 start     = c;
    const b2Vec2 requested = to_m(delta);
    b2Vec2       remaining = requested;

    // 1. out of anything it overlaps (spawned inside a wall, a body pressed into it)
    for (int iteration = 0; iteration < 3; ++iteration) {
        ProbeContext ctx;
        probe(*s, character.id, c, kSkin, ctx);
        b2Vec2 push_out = {0, 0};
        for (int i = 0; i < ctx.count; ++i) {
            const Touch& t = ctx.touches[i];
            if (t.separation < kSkin * 0.5f) {
                const f32 depth = kSkin - t.separation;
                if (b2Dot(push_out, t.normal) < depth) push_out = b2MulAdd(push_out, depth - b2Dot(push_out, t.normal), t.normal);
            }
        }
        if (b2Length(push_out) < 1e-6f) break;
        c = b2Add(c, push_out);
    }

    // 2. sweep: each cast reaches kSkin further than the move and stops kSkin short
    //    of what it hits, keeping the gap Box2D needs to keep reporting the surface.
    bool stepped = false;  // at most one step-up per move
    for (int iteration = 0; iteration < 4; ++iteration) {
        const f32 len = b2Length(remaining);
        if (len < 1e-6f) break;
        const b2Vec2 dir   = {remaining.x / len, remaining.y / len};
        const f32    reach = len + kSkin;
        CastContext  hit;
        if (!cast(*s, character.id, c, {dir.x * reach, dir.y * reach}, hit)) {
            c = b2Add(c, remaining);
            break;
        }
        // stop where the gap *along the surface normal* is kSkin: walking with gravity
        // meets the floor at a shallow angle, so that's further back along `dir`
        const f32 approach = -b2Dot(dir, hit.normal);
        const f32 back     = approach > 1e-3f ? kSkin / approach : len;  // grazing: don't advance into it
        const f32 travel   = SDL_clamp(hit.best * reach - back, 0.0f, len);
        c                  = b2MulAdd(c, travel, dir);
        const b2Vec2 rest  = b2MulSub(remaining, travel, dir);
        // a wall-like hit while walking on the ground: maybe it's a ledge to step up
        // (not a physics body: those get pushed instead)
        const bool  wall_like = hit.normal.x > 0.7f || hit.normal.x < -0.7f;
        const Slot* hit_slot  = slot_of(body_of_shape(hit.shape));
        if (wall_like && was_on_ground && !stepped && hit_slot && hit_slot->kind != Kind::Physics) {
            const f32 len_h = SDL_fabsf(rest.x);
            const b2Vec2 dir_h = {rest.x > 0 ? 1.0f : -1.0f, 0.0f};
            const f32 climbed = try_step(*s, character.id, c, dir_h, len_h);
            if (climbed > 0.0f) {
                stepped   = true;
                remaining = {rest.x - dir_h.x * climbed, 0.0f};
                continue;
            }
        }
        push(hit.shape, rest, hit.normal);
        // slide: drop the part going into the surface
        remaining = b2MulSub(rest, b2Dot(rest, hit.normal), hit.normal);
        if (b2Dot(remaining, requested) <= 0.0f) break;  // would turn back: stop
    }

    // 3. walking down a slope or off a small step: stay on the ground
    if (was_on_ground && requested.y >= 0.0f && requested.x != 0.0f) {
        ProbeContext ctx;
        probe(*s, character.id, c, kSkin * 2.0f, ctx);
        bool grounded = false;
        for (int i = 0; i < ctx.count; ++i) grounded = grounded || ctx.touches[i].normal.y < -0.7f;
        if (!grounded) {
            const f32   snap  = SDL_max(2.0f / g.ppm, SDL_fabsf(requested.x) * 1.5f);
            const f32   reach = snap + kSkin;
            CastContext hit;
            if (cast(*s, character.id, c, {0.0f, reach}, hit) && hit.normal.y < -0.7f) {
                c = b2MulAdd(c, SDL_clamp(hit.best * reach - kSkin, 0.0f, snap), {0.0f, 1.0f});
            }
        }
    }

    // 4. what it ends up resting against
    {
        ProbeContext ctx;
        probe(*s, character.id, c, kSkin * 2.5f, ctx);
        for (int i = 0; i < ctx.count; ++i) {
            // a cast stops kSkin + Box2D's linear slop (0.005 m) short of a surface
            if (ctx.touches[i].separation <= kSkin * 2.0f) classify({ctx.touches[i].normal.x, ctx.touches[i].normal.y}, result);
        }
    }

    b2Body_SetTransform(s->body, c, b2Body_GetRotation(s->body));
    result.moved = to_px(b2Sub(c, start));
    s->last      = result;
    return result;
}

MoveResult last_move(Body character) {
    const Slot* s = slot_of(character);
    return s ? s->last : MoveResult{};
}

// ---- stepping and contacts

void step(f32 dt) {
    g.contacts.clear();
    if (!g.exists || dt <= 0.0f) return;
    g.last_dt = dt;
    b2World_Step(g.id, dt, 4);

    const b2ContactEvents ce = b2World_GetContactEvents(g.id);
    for (int i = 0; i < ce.beginCount; ++i) {
        const Body a = body_of_shape(ce.beginEvents[i].shapeIdA);
        const Body b = body_of_shape(ce.beginEvents[i].shapeIdB);
        if (a.id && b.id && !involves_character(a, b)) begin_touch(a.id, b.id);
    }
    for (int i = 0; i < ce.endCount; ++i) {
        const Body a = body_of_shape(ce.endEvents[i].shapeIdA);
        const Body b = body_of_shape(ce.endEvents[i].shapeIdB);
        if (a.id && b.id && !involves_character(a, b)) end_touch(a.id, b.id);
    }
    const b2SensorEvents se = b2World_GetSensorEvents(g.id);
    for (int i = 0; i < se.beginCount; ++i) {
        const Body a = body_of_shape(se.beginEvents[i].sensorShapeId);
        const Body b = body_of_shape(se.beginEvents[i].visitorShapeId);
        if (a.id && b.id && !involves_character(a, b)) begin_touch(a.id, b.id);
    }
    for (int i = 0; i < se.endCount; ++i) {
        const Body a = body_of_shape(se.endEvents[i].sensorShapeId);
        const Body b = body_of_shape(se.endEvents[i].visitorShapeId);
        if (a.id && b.id && !involves_character(a, b)) end_touch(a.id, b.id);
    }
    update_character_touching();
}

const Array<Contact>& contacts() { return g.contacts; }

bool touching(Body a, Body b) { return has_pair(g.touching, a.id, b.id); }

bool touching_tag(Body body, const char* tag) {
    const u8 t = tag_index(tag, false);
    if (t == 0xFF) return false;
    for (const Pair& p : g.touching) {
        if (p.self != body.id) continue;
        const Slot* o = slot_of({p.other});
        if (o && o->tag == t) return true;
    }
    return false;
}

u32 touching_list(Body body, Body* out, u32 max) {
    u32 n = 0;
    for (const Pair& p : g.touching) {
        if (p.self == body.id && n < max) out[n++] = {p.other};
    }
    return n;
}

// ---- queries

RayHit raycast(Vec2 from, Vec2 to, const char* tag) {
    RayHit        hit;
    b2QueryFilter filter;
    if (!g.exists || !tag_query(tag, filter)) return hit;
    const b2RayResult r = b2World_CastRayClosest(g.id, to_m(from), to_m(to - from), filter);
    if (!r.hit) return hit;
    hit.body     = body_of_shape(r.shapeId);
    hit.point    = to_px(r.point);
    hit.normal   = {r.normal.x, r.normal.y};
    hit.fraction = r.fraction;
    return hit;
}

namespace {
struct Collect {
    Body*  out;
    u32    max;
    u32    count;
    bool   test_point;
    b2Vec2 point;
};

bool collect_callback(b2ShapeId shape, void* context) {
    auto&      c    = *static_cast<Collect*>(context);
    const Body body = body_of_shape(shape);
    if (body.id == 0) return true;
    if (c.test_point && !b2Shape_TestPoint(shape, c.point)) return true;
    for (u32 i = 0; i < c.count && i < c.max; ++i) {
        if (c.out[i] == body) return true;
    }
    if (c.count < c.max) c.out[c.count] = body;
    ++c.count;
    return true;
}
}  // namespace

u32 query_rect(f32 x, f32 y, f32 w, f32 h, Body* out, u32 max, const char* tag) {
    b2QueryFilter filter;
    if (!g.exists || !tag_query(tag, filter)) return 0;
    const f32    hw = w * 0.5f / g.ppm, hh = h * 0.5f / g.ppm;
    const b2Vec2 points[4] = {{-hw, -hh}, {hw, -hh}, {hw, hh}, {-hw, hh}};
    const b2ShapeProxy proxy = b2MakeProxy(points, 4, 0.0f);
    Collect            c{out, max, 0, false, {}};
    b2World_OverlapShape(g.id, to_m({x + w * 0.5f, y + h * 0.5f}), &proxy, filter, collect_callback, &c);
    return c.count < max ? c.count : max;
}

u32 query_point(Vec2 point, Body* out, u32 max, const char* tag) {
    b2QueryFilter filter;
    if (!g.exists || !tag_query(tag, filter)) return 0;
    const b2Vec2 p   = to_m(point);
    const b2AABB box = {{p.x - 0.001f, p.y - 0.001f}, {p.x + 0.001f, p.y + 0.001f}};
    Collect      c{out, max, 0, true, p};
    b2World_OverlapAABB(g.id, b2Vec2{0, 0}, box, filter, collect_callback, &c);
    return c.count < max ? c.count : max;
}

// ---- drawing

// A polygon's points in world pixels.
static void polygon_points(const Slot& s, Vec2* out) {
    const b2Vec2 c = b2Body_GetPosition(s.body);
    const b2Rot  q = b2Body_GetRotation(s.body);
    for (u32 i = 0; i < s.point_count; ++i) out[i] = to_px(b2Add(c, b2RotateVector(q, to_m(s.points[i]))));
}

void draw_body(Body body, gfx::Color color) {
    const Slot* s = slot_of(body);
    if (!s) return;
    if (s->shape_kind == Shape::Circle) {
        draw::circle(center(body), s->w * 0.5f, color);
        return;
    }
    if (s->shape_kind == Shape::Polygon) {
        Vec2 p[kMaxPolygonPoints];
        polygon_points(*s, p);
        for (u32 i = 1; i + 1 < s->point_count; ++i) draw::triangle(p[0], p[i], p[i + 1], color);
        return;
    }
    Vec2 p[4];
    box_corners(*s, p);
    draw::triangle(p[0], p[1], p[2], color);
    draw::triangle(p[0], p[2], p[3], color);
}

void draw_debug() {
    for (const Slot& s : g.slots) {
        if (!s.used) continue;
        gfx::Color color = s.kind == Kind::Physics     ? gfx::rgba(0xffa040ff)
                         : s.kind == Kind::Character ? gfx::rgba(0x50e080ff)
                                                     : gfx::rgba(0xa0a0b0ff);
        if (s.sensor) color = gfx::rgba(0xf0e040c0);
        const Body body{handle_of(s)};
        if (s.shape_kind == Shape::Circle) {
            const Vec2 c = center(body);
            draw::circle_outline(c, s.w * 0.5f, 1.0f, color);
            const f32 a = angle(body);  // a spoke shows rotation
            draw::line(c, {c.x + SDL_cosf(a) * s.w * 0.5f, c.y + SDL_sinf(a) * s.w * 0.5f}, 1.0f, color);
            continue;
        }
        if (s.shape_kind == Shape::Polygon) {
            Vec2 p[kMaxPolygonPoints];
            polygon_points(s, p);
            for (u32 i = 0; i < s.point_count; ++i) draw::line(p[i], p[(i + 1) % s.point_count], 1.0f, color);
            continue;
        }
        Vec2 p[4];
        box_corners(s, p);
        for (int i = 0; i < 4; ++i) draw::line(p[i], p[(i + 1) % 4], 1.0f, color);
        if (s.one_way) draw::line(p[0], p[1], 3.0f, gfx::rgba(0x60a0ffff));  // the side that blocks
    }
}

namespace detail {
void shutdown() { clear(); }
}  // namespace detail

}  // namespace nether::physics
