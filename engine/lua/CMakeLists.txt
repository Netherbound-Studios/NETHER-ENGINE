# nether::lua: Luau scripting + engine bindings. Optional: pure C++ games don't link it.
add_library(nether_lua STATIC
    src/lua.cpp
    src/lua_audio.cpp
    src/lua_core.cpp
    src/lua_extension.cpp
    src/lua_graphics.cpp
    src/lua_input.cpp
    src/lua_system.cpp
)
add_library(nether::lua ALIAS nether_lua)

target_include_directories(nether_lua PUBLIC include PRIVATE src)
target_link_libraries(nether_lua
    PUBLIC  nether::engine Luau.VM  # Luau.VM: extensions and C++ bindings use its C API
    PRIVATE nether::options Luau.Compiler)
