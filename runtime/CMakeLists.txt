# The generic runtime for pure-Lua games: `nova <game folder>`.
nova_add_game(nova_runtime SOURCES main.cpp)
target_link_libraries(nova_runtime PRIVATE nova::lua)
set_target_properties(nova_runtime PROPERTIES
    OUTPUT_NAME nova
    VS_DEBUGGER_COMMAND_ARGUMENTS "${CMAKE_SOURCE_DIR}/games/lua_demo")
