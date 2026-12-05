# The generic runtime for pure-Lua games: `nova <game folder>`. To ship a Lua
# game with its own name and icon, use nova_add_lua_game() (see games/lua_demo).
nova_add_game(nova_runtime SOURCES main.cpp PRODUCT "NOVA Runtime" VERSION ${PROJECT_VERSION})
target_link_libraries(nova_runtime PRIVATE nova::lua)
nova_link_extensions(nova_runtime)  # none: the generic runtime is pure Lua
set_target_properties(nova_runtime PROPERTIES
    OUTPUT_NAME nova
    VS_DEBUGGER_COMMAND_ARGUMENTS "${PROJECT_SOURCE_DIR}/games/lua_demo")
