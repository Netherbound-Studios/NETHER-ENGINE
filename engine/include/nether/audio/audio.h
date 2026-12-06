#pragma once

// Audio: a software mixer on top of SDL audio streams.
//
//   audio::Sound jump = audio::load_sound("sfx/jump.wav");
//   audio::play(jump);                                  // fire and forget
//   audio::Voice engine = audio::play(hum, {.volume = 0.5f, .loop = true});
//   audio::set_pitch(engine, 1.0f + speed * 0.01f);     // control while playing
//   audio::play_music("music/level1.ogg", {.fade_in = 2.0f});
//   audio::set_bus_volume(audio::Bus::Music, 0.7f);     // options menu
//
// Sounds (WAV, OGG) are decoded fully at load time: use them for effects.
// Music (OGG) is streamed while it plays, so long tracks stay small in memory.
// Handles are generation-checked: using a stale Sound/Voice is a harmless no-op.
// If no audio device is available, everything still works silently.

#include "nether/core/types.h"

namespace nether::audio {

struct Sound {
    u32 id = 0;  // 0 = invalid
};

struct Voice {
    u32 id = 0;  // 0 = invalid / not playing
};

// Mixing groups, each with its own volume (e.g. for an options menu).
enum class Bus : u8 { Sfx, Music, Ui, Ambient, Count };

constexpr u32 kSampleRate = 48000;  // mixer rate; sounds are converted to it on load
constexpr i32 kMaxVoices  = 64;     // simultaneous sounds; the oldest is replaced when full

// ---- sounds ----
Sound load_sound(const char* asset_path);
Sound load_sound_from_memory(const void* data, usize size);
void  destroy_sound(Sound sound);  // stops any voices still playing it
bool  sound_valid(Sound sound);
f32   sound_duration(Sound sound);  // seconds

// ---- voices ----
struct PlayParams {
    f32  volume  = 1.0f;
    f32  pan     = 0.0f;  // -1 left .. +1 right
    f32  pitch   = 1.0f;  // playback speed; 2 = an octave up
    bool loop    = false;
    Bus  bus     = Bus::Sfx;
    f32  fade_in = 0.0f;  // seconds
};

Voice play(Sound sound, const PlayParams& params = {});
void  stop(Voice voice, f32 fade_out = 0.0f);
bool  is_playing(Voice voice);
void  set_volume(Voice voice, f32 volume);
void  set_pan(Voice voice, f32 pan);
void  set_pitch(Voice voice, f32 pitch);
void  set_paused(Voice voice, bool paused);
void  stop_all(f32 fade_out = 0.0f);  // voices only; music is separate

// ---- music (one track at a time, crossfaded) ----
struct MusicParams {
    f32  volume  = 1.0f;
    f32  fade_in = 0.0f;  // seconds; the previous track fades out over the same time
    bool loop    = true;
};

bool play_music(const char* asset_path, const MusicParams& params = {});
void stop_music(f32 fade_out = 0.0f);
bool music_playing();
void set_music_volume(f32 volume);

// ---- mixing ----
void set_bus_volume(Bus bus, f32 volume);
f32  bus_volume(Bus bus);
void set_master_volume(f32 volume);
f32  master_volume();
void set_paused_all(bool paused);  // e.g. when the game is paused or backgrounded

bool device_open();  // false = running silently (no audio device)

}  // namespace nether::audio
