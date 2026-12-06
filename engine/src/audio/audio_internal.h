#pragma once

// Engine-internal audio lifecycle.

#include "nether/audio/audio.h"

namespace nether::audio::detail {

// open_device = false runs the mixer without a device (tests drive mix()).
bool init(bool open_device);
void shutdown();
void update();  // once per frame on the main thread: frees finished music tracks

// Mixes `frames` stereo frames into out (interleaved L,R floats, overwritten).
// Called by the audio thread; tests call it directly when no device is open.
void mix(f32* out, u32 frames);

}  // namespace nether::audio::detail
