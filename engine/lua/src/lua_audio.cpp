// nether.audio: sounds, voices, music, buses.
//
//   local jump = nether.audio.load_sound("sfx/jump.wav")
//   nether.audio.play(jump, {volume = 0.8, pitch = 1.1})
//   nether.audio.play_music("music/theme.ogg", {fade_in = 2})
//   nether.audio.set_bus_volume("music", 0.5)

#include "lua_internal.h"

#include "nether/audio/audio.h"

namespace nether::lua {
namespace {

Array<u32> g_sounds;  // loaded by scripts, freed at lua::shutdown

audio::Bus arg_bus(lua_State* L, int i, const char* def) {
    static const char* const kBuses[] = {"sfx", "music", "ui", "ambient", nullptr};
    return static_cast<audio::Bus>(luaL_checkoption(L, i, def, kBuses));
}

int l_load_sound(lua_State* L) {
    const audio::Sound s = audio::load_sound(luaL_checkstring(L, 1));
    if (s.id != 0) g_sounds.push(s.id);
    lua_pushnumber(L, s.id);
    return 1;
}

int l_destroy_sound(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_sounds.size(); ++i) {
        if (g_sounds[i] == id) {
            audio::destroy_sound({id});
            g_sounds.remove_swap(i);
            break;
        }
    }
    return 0;
}

int l_sound_duration(lua_State* L) {
    lua_pushnumber(L, audio::sound_duration({detail::arg_handle(L, 1)}));
    return 1;
}

// play(sound, {volume, pan, pitch, loop, bus, fade_in}?) -> voice
int l_play(lua_State* L) {
    const audio::Sound s = {detail::arg_handle(L, 1)};
    audio::PlayParams  p;
    if (lua_istable(L, 2)) {
        p.volume  = detail::field_f32(L, 2, "volume", 1.0f);
        p.pan     = detail::field_f32(L, 2, "pan", 0.0f);
        p.pitch   = detail::field_f32(L, 2, "pitch", 1.0f);
        p.loop    = detail::field_bool(L, 2, "loop", false);
        p.fade_in = detail::field_f32(L, 2, "fade_in", 0.0f);
        lua_getfield(L, 2, "bus");
        p.bus = arg_bus(L, lua_gettop(L), "sfx");
        lua_pop(L, 1);
    } else if (!lua_isnoneornil(L, 2)) {
        luaL_typeerror(L, 2, "table");
    }
    lua_pushnumber(L, audio::play(s, p).id);
    return 1;
}

int l_stop(lua_State* L) {
    audio::stop({detail::arg_handle(L, 1)}, detail::opt_f32(L, 2, 0.0));
    return 0;
}
int l_is_playing(lua_State* L) {
    lua_pushboolean(L, audio::is_playing({detail::arg_handle(L, 1)}));
    return 1;
}
int l_set_volume(lua_State* L) {
    audio::set_volume({detail::arg_handle(L, 1)}, detail::arg_f32(L, 2));
    return 0;
}
int l_set_pan(lua_State* L) {
    audio::set_pan({detail::arg_handle(L, 1)}, detail::arg_f32(L, 2));
    return 0;
}
int l_set_pitch(lua_State* L) {
    audio::set_pitch({detail::arg_handle(L, 1)}, detail::arg_f32(L, 2));
    return 0;
}
int l_set_paused(lua_State* L) {
    audio::set_paused({detail::arg_handle(L, 1)}, luaL_checkboolean(L, 2) != 0);
    return 0;
}
int l_stop_all(lua_State* L) {
    audio::stop_all(detail::opt_f32(L, 1, 0.0));
    return 0;
}

// play_music(path, {volume, fade_in, loop}?) -> ok
int l_play_music(lua_State* L) {
    const char*        path = luaL_checkstring(L, 1);
    audio::MusicParams p;
    if (lua_istable(L, 2)) {
        p.volume  = detail::field_f32(L, 2, "volume", 1.0f);
        p.fade_in = detail::field_f32(L, 2, "fade_in", 0.0f);
        p.loop    = detail::field_bool(L, 2, "loop", true);
    }
    lua_pushboolean(L, audio::play_music(path, p));
    return 1;
}
int l_stop_music(lua_State* L) {
    audio::stop_music(detail::opt_f32(L, 1, 0.0));
    return 0;
}
int l_music_playing(lua_State* L) {
    lua_pushboolean(L, audio::music_playing());
    return 1;
}
int l_set_music_volume(lua_State* L) {
    audio::set_music_volume(detail::arg_f32(L, 1));
    return 0;
}
int l_set_bus_volume(lua_State* L) {
    const audio::Bus bus = arg_bus(L, 1, nullptr);
    audio::set_bus_volume(bus, detail::arg_f32(L, 2));
    return 0;
}
int l_bus_volume(lua_State* L) {
    lua_pushnumber(L, audio::bus_volume(arg_bus(L, 1, nullptr)));
    return 1;
}
int l_set_master_volume(lua_State* L) {
    audio::set_master_volume(detail::arg_f32(L, 1));
    return 0;
}
int l_master_volume(lua_State* L) {
    lua_pushnumber(L, audio::master_volume());
    return 1;
}

}  // namespace

namespace detail {

void open_audio(lua_State* L) {
    static const Function kFunctions[] = {
        {"load_sound", l_load_sound},
        {"destroy_sound", l_destroy_sound},
        {"sound_duration", l_sound_duration},
        {"play", l_play},
        {"stop", l_stop},
        {"is_playing", l_is_playing},
        {"set_volume", l_set_volume},
        {"set_pan", l_set_pan},
        {"set_pitch", l_set_pitch},
        {"set_paused", l_set_paused},
        {"stop_all", l_stop_all},
        {"play_music", l_play_music},
        {"stop_music", l_stop_music},
        {"music_playing", l_music_playing},
        {"set_music_volume", l_set_music_volume},
        {"set_bus_volume", l_set_bus_volume},
        {"bus_volume", l_bus_volume},
        {"set_master_volume", l_set_master_volume},
        {"master_volume", l_master_volume},
        {nullptr, nullptr},
    };
    lua_getglobal(L, "nether");
    push_library(L, kFunctions);
    lua_setfield(L, -2, "audio");
    lua_pop(L, 1);
}

void release_audio() {
    for (u32 id : g_sounds) audio::destroy_sound({id});
    g_sounds.reset();
}

}  // namespace detail
}  // namespace nether::lua
