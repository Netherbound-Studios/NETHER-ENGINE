# nether::devui: Dear ImGui for development tools (the animation editor, debug
# panels). Only the `nether` dev command links it; nether_player and games don't.
add_library(nether_devui STATIC src/devui.cpp)
add_library(nether::devui ALIAS nether_devui)
target_include_directories(nether_devui PUBLIC include PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
target_link_libraries(nether_devui PUBLIC nether::engine nether_imgui PRIVATE nether::options)
# the engine's sprite shaders, compiled again for this library's pipeline
nether_add_shaders(nether_devui SOURCES
    ${PROJECT_SOURCE_DIR}/engine/shaders/sprite.vert.hlsl
    ${PROJECT_SOURCE_DIR}/engine/shaders/sprite.frag.hlsl)
