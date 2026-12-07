# nether::lua: Luau scripting + engine bindings. Optional: pure C++ games don't link it.
add_library(nether_lua STATIC
    src/lua.cpp
    src/lua_animation.cpp
    src/lua_audio.cpp
    src/lua_core.cpp
    src/lua_extension.cpp
    src/lua_graphics.cpp
    src/lua_input.cpp
    src/lua_physics.cpp
    src/lua_tilemap.cpp
    src/lua_system.cpp
)
add_library(nether::lua ALIAS nether_lua)

target_include_directories(nether_lua PUBLIC include PRIVATE src)
target_link_libraries(nether_lua
    PUBLIC  nether::engine Luau.VM  # Luau.VM: extensions and C++ bindings use its C API
    PRIVATE nether::options Luau.Compiler)

# physics.luau: the friendly nether.physics API (body objects, callbacks) over lua_physics.cpp
nether_embed_file(nether_lua FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/physics.luau SYMBOL nether_physics_luau)
nether_embed_file(nether_lua FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/tilemap.luau SYMBOL nether_tilemap_luau)
nether_embed_file(nether_lua FILE ${CMAKE_CURRENT_SOURCE_DIR}/src/animation.luau SYMBOL nether_animation_luau)
# nether.version: the engine's version string
target_compile_definitions(nether_lua PRIVATE NETHER_VERSION="${PROJECT_VERSION}")
