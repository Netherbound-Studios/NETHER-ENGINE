// Software mixer. One SDL audio stream feeds the device; its callback (on SDL's
// audio thread) calls mix(), which sums every active voice and music track.
//
// Threading: the audio thread reads the State while SDL holds the device
// stream's lock. The main thread takes the same lock (AudioLock) only to swap
// plain data in and out. SDL docs warn that calling SDL audio functions while
// holding it can deadlock, so anything that calls into SDL (creating/destroying
// converter streams, decoding files) happens outside the lock.

#include "audio_internal.h"

#include "nether/core/array.h"
#include "nether/core/fs.h"
#include "nether/core/log.h"
#include "nether/core/math.h"

#include <SDL3/SDL_audio.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_iostream.h>

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#include <stb_vorbis.c>

#include <stdlib.h>  // free() for buffers stb_vorbis allocates

namespace nether::audio {
namespace {

constexpr u32 kChannels      = 2;
constexpr u32 kChunkFrames   = 1024;
constexpr u32 kDecodeFloats  = 4096;
constexpr i32 kMusicTracks   = 2;  // the current track + one fading out
constexpr i32 kBusCount      = static_cast<i32>(Bus::Count);

struct SoundSlot {
    f32* samples    = nullptr;  // interleaved stereo at kSampleRate
    u32  frames     = 0;
    bool used       = false;
    u16  generation = 1;
};

struct VoiceSlot {
    bool active          = false;
    bool paused          = false;
    bool loop            = false;
    bool stop_at_silence = false;
    u32  sound_index     = 0;
    f64  position        = 0.0;  // in frames
    f32  volume          = 1.0f;
    f32  pan             = 0.0f;
    f32  pitch           = 1.0f;
    f32  fade            = 1.0f;  // 0..1, multiplied into volume
    f32  fade_step       = 0.0f;  // per output frame
    Bus  bus             = Bus::Sfx;
    u32  generation      = 1;     // 24 bits used in handles
    u64  started         = 0;     // play order, for voice stealing
};

struct MusicTrack {
    bool             active          = false;
    bool             done            = false;  // set by the audio thread; main thread cleans up
    bool             loop            = true;
    bool             decoder_done    = false;
    bool             stop_at_silence = false;
    Array<u8>        file;                     // compressed OGG, referenced by the decoder
    stb_vorbis*      decoder         = nullptr;
    SDL_AudioStream* converter       = nullptr;  // file rate/channels -> kSampleRate stereo
    i32              channels        = 0;
    f32              volume          = 1.0f;
    f32              fade            = 1.0f;
    f32              fade_step       = 0.0f;
};

struct State {
    SDL_AudioStream* device = nullptr;
    bool             owns_subsystem = false;

    Array<SoundSlot> sounds;
    Array<u32>       free_sounds;

    VoiceSlot  voices[kMaxVoices];
    MusicTrack music[kMusicTracks];

    f32  bus_volume[kBusCount] = {1.0f, 1.0f, 1.0f, 1.0f};
    f32  master                = 1.0f;
    bool paused_all            = false;
    u64  play_counter          = 0;
};

State g;

// Scratch buffers used only on the audio thread (or by tests calling mix()).
f32 g_mix_buffer[kChunkFrames * kChannels];
f32 g_music_buffer[kChunkFrames * kChannels];
f32 g_decode_buffer[kDecodeFloats];

struct AudioLock {
    AudioLock() {
        if (g.device) SDL_LockAudioStream(g.device);
    }
    ~AudioLock() {
        if (g.device) SDL_UnlockAudioStream(g.device);
    }
    AudioLock(const AudioLock&)            = delete;
    AudioLock& operator=(const AudioLock&) = delete;
};

f32 fade_step_for(f32 seconds) { return 1.0f / (seconds * static_cast<f32>(kSampleRate)); }

// ---- handles ----

Sound make_sound_handle(u32 index) { return {(static_cast<u32>(g.sounds[index].generation) << 16) | (index + 1)}; }

SoundSlot* lookup_sound(Sound s) {
    const u32 index = s.id & 0xFFFF;
    if (index == 0 || index > g.sounds.size()) return nullptr;
    SoundSlot& slot = g.sounds[index - 1];
    if (!slot.used || slot.generation != (s.id >> 16)) return nullptr;
    return &slot;
}

// Caller holds AudioLock (voices are modified by the audio thread).
VoiceSlot* lookup_voice(Voice v) {
    const u32 index = v.id & 0xFF;
    if (index == 0 || index > static_cast<u32>(kMaxVoices)) return nullptr;
    VoiceSlot& slot = g.voices[index - 1];
    if (!slot.active || (slot.generation & 0xFFFFFF) != (v.id >> 8)) return nullptr;
    return &slot;
}

// ---- decoding ----

bool convert_to_mixer_format(const SDL_AudioSpec& src, const void* data, usize bytes, SoundSlot& out) {
    const SDL_AudioSpec dst       = {SDL_AUDIO_F32, static_cast<int>(kChannels), static_cast<int>(kSampleRate)};
    Uint8*              converted = nullptr;
    int                 converted_len = 0;
    if (!SDL_ConvertAudioSamples(&src, static_cast<const Uint8*>(data), static_cast<int>(bytes), &dst, &converted,
                                 &converted_len)) {
        NETHER_ERROR("audio conversion failed: %s", SDL_GetError());
        return false;
    }
    out.frames  = static_cast<u32>(converted_len) / (sizeof(f32) * kChannels);
    out.samples = static_cast<f32*>(mem::alloc(converted_len > 0 ? static_cast<usize>(converted_len) : 1));
    SDL_memcpy(out.samples, converted, static_cast<usize>(converted_len));
    SDL_free(converted);
    return true;
}

bool decode(const void* data, usize size, SoundSlot& out) {
    const auto* bytes = static_cast<const u8*>(data);
    if (size >= 4 && SDL_memcmp(bytes, "RIFF", 4) == 0) {
        SDL_AudioSpec spec = {};
        Uint8*        pcm  = nullptr;
        Uint32        len  = 0;
        if (!SDL_LoadWAV_IO(SDL_IOFromConstMem(data, size), true, &spec, &pcm, &len)) {
            NETHER_ERROR("WAV decode failed: %s", SDL_GetError());
            return false;
        }
        const bool ok = convert_to_mixer_format(spec, pcm, len, out);
        SDL_free(pcm);
        return ok;
    }
    if (size >= 4 && SDL_memcmp(bytes, "OggS", 4) == 0) {
        int    channels = 0, rate = 0;
        short* pcm      = nullptr;
        const int samples = stb_vorbis_decode_memory(bytes, static_cast<int>(size), &channels, &rate, &pcm);
        if (samples < 0 || !pcm) {
            NETHER_ERROR("OGG decode failed");
            return false;
        }
        const SDL_AudioSpec spec = {SDL_AUDIO_S16, channels, rate};
        const bool ok = convert_to_mixer_format(spec, pcm, static_cast<usize>(samples) * channels * sizeof(short), out);
        free(pcm);
        return ok;
    }
    NETHER_ERROR("unknown audio format (expected WAV or OGG)");
    return false;
}

// ---- mixing (audio thread) ----

// Advances a fade by one frame. Returns false when a stopping fade reaches silence.
bool step_fade(f32& fade, f32& step, bool stop_at_silence) {
    if (step == 0.0f) return true;
    fade += step;
    if (fade >= 1.0f) {
        fade = 1.0f;
        step = 0.0f;
    } else if (fade <= 0.0f) {
        fade = 0.0f;
        step = 0.0f;
        if (stop_at_silence) return false;
    }
    return true;
}

void mix_voice(VoiceSlot& v, f32* out, u32 frames) {
    if (v.paused) return;
    const SoundSlot& s = g.sounds[v.sound_index];
    if (!s.used || s.frames == 0) {
        v.active = false;
        return;
    }
    const f32  gain   = v.volume * g.bus_volume[static_cast<i32>(v.bus)] * g.master;
    const f32  left   = gain * (v.pan > 0.0f ? 1.0f - v.pan : 1.0f);
    const f32  right  = gain * (v.pan < 0.0f ? 1.0f + v.pan : 1.0f);
    const f32* data   = s.samples;
    const u32  length = s.frames;

    for (u32 i = 0; i < frames; ++i) {
        const u32 index = static_cast<u32>(v.position);
        const f32 frac  = static_cast<f32>(v.position - static_cast<f64>(index));
        u32       next  = index + 1;
        if (next >= length) next = v.loop ? 0 : index;

        const f32 l = lerp(data[index * 2], data[next * 2], frac);
        const f32 r = lerp(data[index * 2 + 1], data[next * 2 + 1], frac);
        out[i * 2] += l * left * v.fade;
        out[i * 2 + 1] += r * right * v.fade;

        if (!step_fade(v.fade, v.fade_step, v.stop_at_silence)) {
            v.active = false;
            return;
        }
        v.position += v.pitch;
        if (v.position >= static_cast<f64>(length)) {
            if (!v.loop) {
                v.active = false;
                return;
            }
            v.position = SDL_fmod(v.position, static_cast<f64>(length));
        }
    }
}

void mix_music(MusicTrack& t, f32* out, u32 frames) {
    const int needed = static_cast<int>(frames * kChannels * sizeof(f32));

    bool just_looped = false;
    while (!t.decoder_done && SDL_GetAudioStreamAvailable(t.converter) < needed) {
        const int per_channel = stb_vorbis_get_samples_float_interleaved(
            t.decoder, t.channels, g_decode_buffer, static_cast<int>(kDecodeFloats));
        if (per_channel > 0) {
            SDL_PutAudioStreamData(t.converter, g_decode_buffer,
                                   per_channel * t.channels * static_cast<int>(sizeof(f32)));
            just_looped = false;
        } else if (t.loop && !just_looped) {
            stb_vorbis_seek_start(t.decoder);
            just_looped = true;  // an empty file must not loop forever
        } else {
            SDL_FlushAudioStream(t.converter);
            t.decoder_done = true;
        }
    }

    const int got        = SDL_GetAudioStreamData(t.converter, g_music_buffer, needed);
    const u32 got_frames = got > 0 ? static_cast<u32>(got) / (kChannels * sizeof(f32)) : 0;
    const f32 gain       = t.volume * g.bus_volume[static_cast<i32>(Bus::Music)] * g.master;
    for (u32 i = 0; i < got_frames; ++i) {
        out[i * 2] += g_music_buffer[i * 2] * gain * t.fade;
        out[i * 2 + 1] += g_music_buffer[i * 2 + 1] * gain * t.fade;
        if (!step_fade(t.fade, t.fade_step, t.stop_at_silence)) {
            t.done = true;
            return;
        }
    }
    if (t.decoder_done && got_frames < frames) t.done = true;
}

void SDLCALL device_callback(void*, SDL_AudioStream* stream, int additional_amount, int) {
    const int frame_bytes = static_cast<int>(kChannels * sizeof(f32));
    while (additional_amount > 0) {
        u32 frames = static_cast<u32>((additional_amount + frame_bytes - 1) / frame_bytes);
        if (frames > kChunkFrames) frames = kChunkFrames;
        detail::mix(g_mix_buffer, frames);
        SDL_PutAudioStreamData(stream, g_mix_buffer, static_cast<int>(frames) * frame_bytes);
        additional_amount -= static_cast<int>(frames) * frame_bytes;
    }
}

// ---- music track lifetime (main thread, outside the lock) ----

void release_track(MusicTrack& t) {
    if (t.decoder) stb_vorbis_close(t.decoder);
    if (t.converter) SDL_DestroyAudioStream(t.converter);
    t = MusicTrack();
}

// Detaches finished tracks under the lock, then frees them outside it.
void collect_finished_music() {
    MusicTrack finished[kMusicTracks];
    {
        AudioLock lock;
        for (i32 i = 0; i < kMusicTracks; ++i) {
            if (g.music[i].active && g.music[i].done) {
                finished[i]   = static_cast<MusicTrack&&>(g.music[i]);
                g.music[i]    = MusicTrack();
            }
        }
    }
    for (MusicTrack& t : finished) {
        if (t.active) release_track(t);
    }
}

}  // namespace

// ---- sounds ----

Sound load_sound_from_memory(const void* data, usize size) {
    if (!data || size == 0) return {};
    SoundSlot decoded;
    if (!decode(data, size, decoded)) return {};

    AudioLock lock;  // the sound table may reallocate; the audio thread reads it
    u32       index;
    if (!g.free_sounds.empty()) {
        index = g.free_sounds.back();
        g.free_sounds.pop();
    } else {
        if (g.sounds.size() >= 0xFFFF) {
            mem::free(decoded.samples);
            NETHER_ERROR("load_sound: too many sounds");
            return {};
        }
        index = g.sounds.size();
        g.sounds.push(SoundSlot{});
    }
    SoundSlot& slot = g.sounds[index];
    slot.samples    = decoded.samples;
    slot.frames     = decoded.frames;
    slot.used       = true;
    return make_sound_handle(index);
}

Sound load_sound(const char* asset_path) {
    Array<u8> bytes;
    if (!fs::read_asset(asset_path, bytes)) return {};
    const Sound s = load_sound_from_memory(bytes.data(), bytes.size());
    if (s.id == 0) NETHER_ERROR("load_sound: failed to load '%s'", asset_path);
    return s;
}

void destroy_sound(Sound sound) {
    f32* samples = nullptr;
    {
        AudioLock  lock;
        SoundSlot* slot = lookup_sound(sound);
        if (!slot) return;
        const u32 index = (sound.id & 0xFFFF) - 1;
        for (VoiceSlot& v : g.voices) {
            if (v.active && v.sound_index == index) v.active = false;
        }
        samples          = slot->samples;
        slot->samples    = nullptr;
        slot->frames     = 0;
        slot->used       = false;
        slot->generation = static_cast<u16>(slot->generation == 0xFFFF ? 1 : slot->generation + 1);
        g.free_sounds.push(index);
    }
    mem::free(samples);
}

bool sound_valid(Sound sound) { return lookup_sound(sound) != nullptr; }

f32 sound_duration(Sound sound) {
    const SoundSlot* slot = lookup_sound(sound);
    return slot ? static_cast<f32>(slot->frames) / static_cast<f32>(kSampleRate) : 0.0f;
}

// ---- voices ----

Voice play(Sound sound, const PlayParams& params) {
    AudioLock        lock;
    const SoundSlot* s = lookup_sound(sound);
    if (!s) return {};

    // A free slot, or steal the oldest voice (preferring non-looping ones).
    i32 pick = -1;
    for (i32 i = 0; i < kMaxVoices && pick < 0; ++i) {
        if (!g.voices[i].active) pick = i;
    }
    if (pick < 0) {
        for (int pass = 0; pass < 2 && pick < 0; ++pass) {
            u64 oldest = ~0ull;
            for (i32 i = 0; i < kMaxVoices; ++i) {
                const VoiceSlot& v = g.voices[i];
                if (pass == 0 && v.loop) continue;
                if (v.started < oldest) {
                    oldest = v.started;
                    pick   = i;
                }
            }
        }
    }

    VoiceSlot& v      = g.voices[pick];
    const u32  gen    = (v.generation + 1) & 0xFFFFFF;
    v                 = VoiceSlot();
    v.generation      = gen == 0 ? 1 : gen;
    v.active          = true;
    v.loop            = params.loop;
    v.sound_index     = (sound.id & 0xFFFF) - 1;
    v.volume          = params.volume < 0.0f ? 0.0f : params.volume;
    v.pan             = clamp(params.pan, -1.0f, 1.0f);
    v.pitch           = clamp(params.pitch, 0.01f, 16.0f);
    v.bus             = params.bus < Bus::Count ? params.bus : Bus::Sfx;
    v.started         = ++g.play_counter;
    if (params.fade_in > 0.0f) {
        v.fade      = 0.0f;
        v.fade_step = fade_step_for(params.fade_in);
    }
    return {(v.generation << 8) | static_cast<u32>(pick + 1)};
}

void stop(Voice voice, f32 fade_out) {
    AudioLock  lock;
    VoiceSlot* v = lookup_voice(voice);
    if (!v) return;
    if (fade_out <= 0.0f) {
        v->active = false;
    } else {
        v->fade_step       = -fade_step_for(fade_out);
        v->stop_at_silence = true;
    }
}

bool is_playing(Voice voice) {
    AudioLock lock;
    return lookup_voice(voice) != nullptr;
}

void set_volume(Voice voice, f32 volume) {
    AudioLock lock;
    if (VoiceSlot* v = lookup_voice(voice)) v->volume = volume < 0.0f ? 0.0f : volume;
}

void set_pan(Voice voice, f32 pan) {
    AudioLock lock;
    if (VoiceSlot* v = lookup_voice(voice)) v->pan = clamp(pan, -1.0f, 1.0f);
}

void set_pitch(Voice voice, f32 pitch) {
    AudioLock lock;
    if (VoiceSlot* v = lookup_voice(voice)) v->pitch = clamp(pitch, 0.01f, 16.0f);
}

void set_paused(Voice voice, bool paused) {
    AudioLock lock;
    if (VoiceSlot* v = lookup_voice(voice)) v->paused = paused;
}

void stop_all(f32 fade_out) {
    AudioLock lock;
    for (VoiceSlot& v : g.voices) {
        if (!v.active) continue;
        if (fade_out <= 0.0f) {
            v.active = false;
        } else {
            v.fade_step       = -fade_step_for(fade_out);
            v.stop_at_silence = true;
        }
    }
}

// ---- music ----

bool play_music(const char* asset_path, const MusicParams& params) {
    collect_finished_music();

    // Everything that touches SDL or the file system happens before locking.
    MusicTrack track;
    if (!fs::read_asset(asset_path, track.file)) return false;
    if (track.file.size() < 4 || SDL_memcmp(track.file.data(), "OggS", 4) != 0) {
        NETHER_ERROR("play_music: '%s' is not an OGG file (play WAV music with play() on Bus::Music)", asset_path);
        return false;
    }
    int error     = 0;
    track.decoder = stb_vorbis_open_memory(track.file.data(), static_cast<int>(track.file.size()), &error, nullptr);
    if (!track.decoder) {
        NETHER_ERROR("play_music: cannot decode '%s' (stb_vorbis error %d)", asset_path, error);
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(track.decoder);
    const SDL_AudioSpec   src  = {SDL_AUDIO_F32, info.channels, static_cast<int>(info.sample_rate)};
    const SDL_AudioSpec   dst  = {SDL_AUDIO_F32, static_cast<int>(kChannels), static_cast<int>(kSampleRate)};
    track.converter            = SDL_CreateAudioStream(&src, &dst);
    if (!track.converter) {
        NETHER_ERROR("play_music: SDL_CreateAudioStream failed: %s", SDL_GetError());
        release_track(track);
        return false;
    }
    track.channels = info.channels;
    track.active   = true;
    track.loop     = params.loop;
    track.volume   = params.volume < 0.0f ? 0.0f : params.volume;
    if (params.fade_in > 0.0f) {
        track.fade      = 0.0f;
        track.fade_step = fade_step_for(params.fade_in);
    }

    MusicTrack evicted;
    {
        AudioLock lock;
        // Fade out (or cut) whatever is playing; reuse a free slot or the oldest.
        i32 slot = -1;
        for (i32 i = 0; i < kMusicTracks; ++i) {
            MusicTrack& t = g.music[i];
            if (!t.active) {
                if (slot < 0) slot = i;
                continue;
            }
            if (params.fade_in > 0.0f && !t.stop_at_silence) {
                t.fade_step       = -fade_step_for(params.fade_in);
                t.stop_at_silence = true;
            } else {
                t.done = true;  // cut immediately
            }
        }
        if (slot < 0) {
            // Both slots busy (a crossfade in progress): replace the quieter one.
            slot    = g.music[0].fade <= g.music[1].fade ? 0 : 1;
            evicted = static_cast<MusicTrack&&>(g.music[slot]);
        }
        g.music[slot] = static_cast<MusicTrack&&>(track);
    }
    if (evicted.active) release_track(evicted);
    return true;
}

void stop_music(f32 fade_out) {
    {
        AudioLock lock;
        for (MusicTrack& t : g.music) {
            if (!t.active) continue;
            if (fade_out > 0.0f) {
                t.fade_step       = -fade_step_for(fade_out);
                t.stop_at_silence = true;
            } else {
                t.done = true;
            }
        }
    }
    collect_finished_music();
}

bool music_playing() {
    AudioLock lock;
    for (const MusicTrack& t : g.music) {
        if (t.active && !t.done && !t.stop_at_silence) return true;
    }
    return false;
}

void set_music_volume(f32 volume) {
    AudioLock lock;
    for (MusicTrack& t : g.music) {
        if (t.active && !t.stop_at_silence) t.volume = volume < 0.0f ? 0.0f : volume;
    }
}

// ---- mixing controls ----

void set_bus_volume(Bus bus, f32 volume) {
    if (bus >= Bus::Count) return;
    AudioLock lock;
    g.bus_volume[static_cast<i32>(bus)] = volume < 0.0f ? 0.0f : volume;
}

f32 bus_volume(Bus bus) { return bus < Bus::Count ? g.bus_volume[static_cast<i32>(bus)] : 0.0f; }

void set_master_volume(f32 volume) {
    AudioLock lock;
    g.master = volume < 0.0f ? 0.0f : volume;
}

f32 master_volume() { return g.master; }

void set_paused_all(bool paused) {
    AudioLock lock;
    g.paused_all = paused;
}

bool device_open() { return g.device != nullptr; }

// ---- lifecycle ----

namespace detail {

bool init(bool open_device) {
    if (!open_device) return true;

    if (!SDL_WasInit(SDL_INIT_AUDIO)) {
        if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
            NETHER_WARN("audio unavailable (%s); running silently", SDL_GetError());
            return true;
        }
        g.owns_subsystem = true;
    }
    const SDL_AudioSpec spec = {SDL_AUDIO_F32, static_cast<int>(kChannels), static_cast<int>(kSampleRate)};
    g.device = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, device_callback, nullptr);
    if (!g.device) {
        NETHER_WARN("no audio device (%s); running silently", SDL_GetError());
        return true;
    }
    SDL_ResumeAudioStreamDevice(g.device);
    NETHER_INFO("audio: %s", SDL_GetAudioDeviceName(SDL_GetAudioStreamDevice(g.device)));
    return true;
}

void shutdown() {
    if (g.device) {
        SDL_DestroyAudioStream(g.device);  // stops the callback first
        g.device = nullptr;
    }
    for (MusicTrack& t : g.music) {
        if (t.active) release_track(t);
    }
    for (SoundSlot& s : g.sounds) {
        mem::free(s.samples);
    }
    if (g.owns_subsystem) SDL_QuitSubSystem(SDL_INIT_AUDIO);
    g = State();
}

void update() { collect_finished_music(); }

void mix(f32* out, u32 frames) {
    SDL_memset(out, 0, static_cast<usize>(frames) * kChannels * sizeof(f32));
    if (g.paused_all) return;

    for (VoiceSlot& v : g.voices) {
        if (v.active) mix_voice(v, out, frames);
    }
    for (MusicTrack& t : g.music) {
        if (t.active && !t.done) mix_music(t, out, frames);
    }
    for (u32 i = 0; i < frames * kChannels; ++i) {
        out[i] = clamp(out[i], -1.0f, 1.0f);
    }
}

}  // namespace detail
}  // namespace nether::audio
