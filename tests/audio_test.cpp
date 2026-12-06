// Audio mixer tests. The mixer runs without an audio device and the tests call
// mix() directly, so results are exact and deterministic.
//
// Optional: set NETHER_TEST_OGG to the path of an .ogg file to also test OGG
// decoding and streamed music.

#include "audio/audio_internal.h"
#include "test.h"

#include <nether/nether.h>

#include <SDL3/SDL.h>

using namespace nether;
using namespace nether::audio;

namespace {

void put_u16(Array<u8>& out, u16 v) {
    out.push(static_cast<u8>(v & 0xFF));
    out.push(static_cast<u8>(v >> 8));
}

void put_u32(Array<u8>& out, u32 v) {
    put_u16(out, static_cast<u16>(v & 0xFFFF));
    put_u16(out, static_cast<u16>(v >> 16));
}

void put_tag(Array<u8>& out, const char* tag) {
    for (int i = 0; i < 4; ++i) out.push(static_cast<u8>(tag[i]));
}

// A 16-bit PCM WAV file in memory.
void make_wav(Array<u8>& out, u32 rate, u16 channels, const i16* samples, u32 frames) {
    const u32 data_bytes = frames * channels * 2;
    out.clear();
    put_tag(out, "RIFF");
    put_u32(out, 36 + data_bytes);
    put_tag(out, "WAVE");
    put_tag(out, "fmt ");
    put_u32(out, 16);
    put_u16(out, 1);  // PCM
    put_u16(out, channels);
    put_u32(out, rate);
    put_u32(out, rate * channels * 2);
    put_u16(out, static_cast<u16>(channels * 2));
    put_u16(out, 16);
    put_tag(out, "data");
    put_u32(out, data_bytes);
    for (u32 i = 0; i < frames * channels; ++i) put_u16(out, static_cast<u16>(samples[i]));
}

// 100 stereo frames: left = 0.5, right = -0.25.
Sound make_constant_sound() {
    i16 pcm[200];
    for (int i = 0; i < 100; ++i) {
        pcm[i * 2]     = 16384;
        pcm[i * 2 + 1] = -8192;
    }
    Array<u8> wav;
    make_wav(wav, kSampleRate, 2, pcm, 100);
    return load_sound_from_memory(wav.data(), wav.size());
}

// 1000 mono frames ramping up: sample i = i * 32 / 32768.
Sound make_ramp_sound() {
    i16 pcm[1000];
    for (int i = 0; i < 1000; ++i) pcm[i] = static_cast<i16>(i * 32);
    Array<u8> wav;
    make_wav(wav, kSampleRate, 1, pcm, 1000);
    return load_sound_from_memory(wav.data(), wav.size());
}

f32 g_out[4096 * 2];

void mix(u32 frames) { detail::mix(g_out, frames); }
f32  left(u32 frame) { return g_out[frame * 2]; }
f32  right(u32 frame) { return g_out[frame * 2 + 1]; }
bool approx(f32 a, f32 b) { return SDL_fabsf(a - b) < 1e-4f; }

void reset() {
    detail::shutdown();
    detail::init(false);
}

}  // namespace

NETHER_TEST(wav_load_and_duration) {
    reset();
    const Sound s = make_constant_sound();
    CHECK(sound_valid(s));
    CHECK(approx(sound_duration(s), 100.0f / kSampleRate));
    CHECK(load_sound_from_memory("garbage!", 8).id == 0);
    CHECK(!device_open());
}

NETHER_TEST(play_mixes_samples) {
    reset();
    const Voice v = play(make_constant_sound());
    CHECK(is_playing(v));
    mix(50);
    CHECK(approx(left(0), 0.5f) && approx(right(0), -0.25f));
    CHECK(approx(left(49), 0.5f) && approx(right(49), -0.25f));
}

NETHER_TEST(silence_when_nothing_plays) {
    reset();
    mix(64);
    bool silent = true;
    for (u32 i = 0; i < 64; ++i) silent = silent && left(i) == 0.0f && right(i) == 0.0f;
    CHECK(silent);
}

NETHER_TEST(volume_pan_bus_master) {
    reset();
    PlayParams p;
    p.volume = 0.5f;
    p.pan    = 1.0f;  // hard right
    play(make_constant_sound(), p);
    mix(4);
    CHECK(approx(left(0), 0.0f));
    CHECK(approx(right(0), -0.125f));

    reset();
    set_bus_volume(Bus::Sfx, 0.5f);
    set_master_volume(0.5f);
    play(make_constant_sound());
    PlayParams ui;
    ui.bus = Bus::Ui;
    play(make_constant_sound(), ui);  // Ui bus unaffected by the Sfx volume
    mix(4);
    CHECK(approx(left(0), 0.5f * 0.25f + 0.5f * 0.5f));
}

NETHER_TEST(one_shot_ends_and_handle_goes_stale) {
    reset();
    const Voice v = play(make_constant_sound());
    mix(150);
    CHECK(approx(left(99), 0.5f));
    CHECK(left(100) == 0.0f && left(149) == 0.0f);
    CHECK(!is_playing(v));
    set_volume(v, 1.0f);  // stale handle: no effect, no crash
    stop(v);
}

NETHER_TEST(looping_wraps) {
    reset();
    PlayParams p;
    p.loop        = true;
    const Voice v = play(make_constant_sound(), p);
    mix(250);
    CHECK(approx(left(100), 0.5f) && approx(left(249), 0.5f));
    CHECK(is_playing(v));
    stop(v);
    CHECK(!is_playing(v));
    mix(4);
    CHECK(left(0) == 0.0f);
}

NETHER_TEST(pitch_resamples) {
    reset();
    PlayParams p;
    p.pitch = 2.0f;
    play(make_ramp_sound(), p);
    mix(100);
    // At pitch 2, output frame k reads source frame 2k.
    CHECK(approx(left(10), 20.0f * 32.0f / 32768.0f));
    CHECK(approx(left(99), 198.0f * 32.0f / 32768.0f));
    CHECK(approx(left(10), right(10)));  // mono -> both channels

    reset();
    p.pitch = 0.5f;
    play(make_ramp_sound(), p);
    mix(4);
    CHECK(approx(left(1), 0.5f * 32.0f / 32768.0f));  // halfway between frames 0 and 1
}

NETHER_TEST(fades) {
    reset();
    PlayParams p;
    p.loop        = true;
    p.fade_in     = 0.001f;  // 48 frames
    const Voice v = play(make_constant_sound(), p);
    mix(100);
    CHECK(left(0) == 0.0f);
    CHECK(left(24) > 0.2f && left(24) < 0.3f);  // about half way
    CHECK(approx(left(60), 0.5f));

    stop(v, 0.001f);
    CHECK(is_playing(v));  // still fading out
    mix(100);
    CHECK(left(0) > 0.4f);
    CHECK(left(99) == 0.0f);
    CHECK(!is_playing(v));
}

NETHER_TEST(voice_stealing_prefers_oldest_one_shot) {
    reset();
    const Sound s = make_constant_sound();
    PlayParams  looped;
    looped.loop       = true;
    const Voice music = play(s, looped);  // oldest, but looping: protected
    Voice       first = {};
    for (int i = 1; i < kMaxVoices; ++i) {
        const Voice v = play(s);
        if (i == 1) first = v;
    }
    CHECK(is_playing(first));
    const Voice extra = play(s);  // pool is full: steals `first`
    CHECK(is_playing(extra));
    CHECK(!is_playing(first));
    CHECK(is_playing(music));
}

NETHER_TEST(destroy_sound_stops_its_voices) {
    reset();
    const Sound s = make_constant_sound();
    PlayParams  p;
    p.loop        = true;
    const Voice v = play(s, p);
    destroy_sound(s);
    CHECK(!sound_valid(s));
    CHECK(!is_playing(v));
    CHECK(play(s).id == 0);
    const Sound again = make_constant_sound();  // reuses the slot with a new generation
    CHECK(sound_valid(again) && !sound_valid(s));
    mix(4);
    CHECK(left(0) == 0.0f);
}

NETHER_TEST(resamples_on_load) {
    reset();
    i16 pcm[100] = {};
    Array<u8> wav;
    make_wav(wav, 24000, 1, pcm, 100);
    const Sound s = load_sound_from_memory(wav.data(), wav.size());
    CHECK(SDL_fabsf(sound_duration(s) - 100.0f / 24000.0f) < 0.0005f);
}

NETHER_TEST(clipping_and_pause_all) {
    reset();
    const Sound s = make_constant_sound();
    play(s);
    play(s);
    play(s);  // 3 x 0.5 = 1.5 -> clamped
    mix(4);
    CHECK(approx(left(0), 1.0f));
    set_paused_all(true);
    mix(4);
    CHECK(left(0) == 0.0f);
    set_paused_all(false);
    mix(4);
    CHECK(approx(left(0), 1.0f));
}

NETHER_TEST(optional_ogg_sound_and_music) {
    const char* path = SDL_getenv("NETHER_TEST_OGG");
    if (!path) {
        printf("  (set NETHER_TEST_OGG=<file.ogg> to test OGG decoding)\n");
        return;
    }
    reset();
    Array<u8> bytes;
    CHECK(fs::read_file(path, bytes));
    const Sound s = load_sound_from_memory(bytes.data(), bytes.size());
    CHECK(sound_valid(s));
    CHECK(sound_duration(s) > 0.5f);
    printf("  ogg sound: %.2f s\n", static_cast<double>(sound_duration(s)));

    // Streamed music: point the asset root at the file's folder.
    char dir[1024];
    SDL_strlcpy(dir, path, sizeof(dir));
    char* slash = SDL_strrchr(dir, '/');
    if (char* bs = SDL_strrchr(dir, '\\'); bs > slash) slash = bs;
    CHECK(slash != nullptr);
    if (!slash) return;
    const char* file = path + (slash - dir) + 1;
    slash[1]         = '\0';
    fs::set_asset_root(dir);

    CHECK(play_music(file));
    CHECK(music_playing());
    f32 energy = 0.0f;
    for (int chunk = 0; chunk < 48; ++chunk) {  // 1 second
        mix(1000);
        for (u32 i = 0; i < 1000; ++i) energy += SDL_fabsf(left(i)) + SDL_fabsf(right(i));
    }
    printf("  music energy over 1 s: %.1f\n", static_cast<double>(energy));
    CHECK(energy > 10.0f);

    MusicParams crossfade;
    crossfade.fade_in = 0.01f;
    CHECK(play_music(file, crossfade));  // crossfade into a second copy
    for (int chunk = 0; chunk < 4; ++chunk) mix(1000);
    detail::update();  // frees the faded-out track
    CHECK(music_playing());
    stop_music();
    CHECK(!music_playing());
    CHECK(!play_music("missing.ogg"));
    fs::set_asset_root(nullptr);
}

int main(int, char**) {
    detail::init(false);
    const int result = nether_test::run_all();
    detail::shutdown();
    if (mem::live_allocations() != 0) {
        printf("audio_test: %lld allocation(s) leaked\n", static_cast<long long>(mem::live_allocations()));
        return 1;
    }
    return result;
}
