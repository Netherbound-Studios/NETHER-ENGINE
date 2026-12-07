#pragma once

// Dear ImGui for NETHER's development tools, rendered with SDL_GPU on top of the
// frame. Dev builds only (the `nether` command); see engine/devui/CMakeLists.txt.
//
//   devui::init(nether::window());             // in AppConfig::init
//   devui::process_event(event);               // in AppConfig::event
//   devui::new_frame();  ...ImGui::Begin...    // in update
//   draw::begin(frame); ... draw::end();
//   devui::render(frame);                      // last thing in render
//
// Engine textures show in ImGui with devui::texture_id(texture).

#include "nether/gfx/gfx.h"
#include "nether/gfx/texture.h"

#include <imgui.h>

union SDL_Event;
struct SDL_Window;

namespace nether::devui {

bool init(SDL_Window* window);  // null: headless (tests), display size from ImGui::GetIO()
void shutdown();
void process_event(const SDL_Event& event);
void new_frame();
void render(gfx::Frame& frame);  // draws the UI over the frame's target
// Draws the UI into an engine render target instead (screenshots, tests). Instead of render().
void render_to(gfx::Frame& frame, gfx::Texture target);

// Whether ImGui wants the input (don't treat that click/key as game input).
bool wants_mouse();
bool wants_keyboard();

inline ImTextureID texture_id(gfx::Texture texture) { return static_cast<ImTextureID>(texture.id); }

}  // namespace nether::devui
