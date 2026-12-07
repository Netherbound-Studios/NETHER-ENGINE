# The runtime for pure-Lua games, as two executables:
#
#   nether.exe         the developer tool: `nether <game folder>` runs a game (F5 reloads),
#                    `nether new` / `nether package` (tools.cpp). A console program, so
#                    print() and errors show in the terminal.
#   nether_player.exe  the same runtime without the tools, windowed: `nether package`
#                    copies it as the shipped game's exe, next to its data.pak.
#
# `package_runtime` zips both with the docs and the demo: the NETHER download, with which
# Lua games need no C++ toolchain. A game that wants its own icon/version info or
# native extensions uses nether_add_lua_game() instead (see games/lua_demo).

nether_add_game(nether_player SOURCES main.cpp PRODUCT "NETHER Game" VERSION ${PROJECT_VERSION})
target_link_libraries(nether_player PRIVATE nether::lua)
nether_link_extensions(nether_player)  # none: pure Lua

# `nether package`'s platform part (see exe_resources.h)
if(WIN32)
    set(_exe_resources exe_resources_win32.cpp exe_layout_flat.cpp)
elseif(APPLE)
    set(_exe_resources exe_resources_macos.cpp)  # <name>.app
elseif(UNIX)
    set(_exe_resources exe_resources_posix.cpp exe_layout_flat.cpp)  # restores the execute bit
else()
    set(_exe_resources exe_resources_none.cpp exe_layout_flat.cpp)
endif()
nether_add_game(nether_runtime SOURCES main.cpp tools.cpp tools.h animate.cpp exe_resources.h ${_exe_resources} PRODUCT "NETHER Runtime" VERSION ${PROJECT_VERSION})
target_link_libraries(nether_runtime PRIVATE nether::lua nether::devui yyjson)  # devui: `nether animate`
nether_link_extensions(nether_runtime)
target_include_directories(nether_runtime PRIVATE ${PROJECT_SOURCE_DIR}/engine/src/core)  # pak_format.h
# NETHER_REPO: the GitHub repo whose releases `nether update` installs (forks change it)
set(NETHER_REPO "Netherbound-Studios/NETHER-ENGINE" CACHE STRING "GitHub owner/repo that publishes NETHER releases")
target_compile_definitions(nether_runtime PRIVATE NETHER_RUNTIME_TOOLS=1 NETHER_RUNTIME_VERSION="${PROJECT_VERSION}" NETHER_REPO="${NETHER_REPO}")
set_target_properties(nether_runtime PROPERTIES
    OUTPUT_NAME nether
    WIN32_EXECUTABLE FALSE  # a console program in every config
    VS_DEBUGGER_COMMAND_ARGUMENTS "${PROJECT_SOURCE_DIR}/games/lua_demo")

# `nether check`: the Luau type checker with the API definitions. Luau.Analysis
# uses exceptions, so this part is its own library built with them on (not with
# nether::options); nether_player and shipped games never link it.
add_library(nether_luau_check_lib STATIC ${PROJECT_SOURCE_DIR}/tools/luau_check/luau_check.cpp)
target_include_directories(nether_luau_check_lib PUBLIC ${PROJECT_SOURCE_DIR}/tools/luau_check)
target_link_libraries(nether_luau_check_lib PRIVATE Luau.Analysis)
if(MSVC)
    target_compile_options(nether_luau_check_lib PRIVATE /W4 /utf-8 /EHsc)
    target_link_options(nether_runtime PRIVATE /STACK:8388608)  # the type checker recurses deeply
endif()
target_link_libraries(nether_runtime PRIVATE nether_luau_check_lib)
nether_embed_file(nether_runtime FILE ${PROJECT_SOURCE_DIR}/engine/lua/types/nether.d.luau SYMBOL nether_definitions)
if(APPLE)  # the packaged .app's icon when conf.luau has none, and its LSMinimumSystemVersion
    nether_embed_file(nether_runtime FILE ${NETHER_DEFAULT_ICON} SYMBOL nether_default_icon)
    target_compile_definitions(nether_runtime PRIVATE NETHER_MACOS_MIN_VERSION="${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
# `nether package` copies these from next to nether.exe
add_dependencies(nether_runtime nether_player)
add_custom_command(TARGET nether_runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NETHER_THIRD_PARTY_NOTICES} $<TARGET_FILE_DIR:nether_runtime>/THIRD_PARTY_NOTICES.txt
    VERBATIM)

# ---- the download: dist/NETHER-<version>-<platform>/ + .zip
set(platform ${NETHER_PLATFORM_NAME})  # cmake/NetherPackage.cmake
set(dist_name NETHER-${PROJECT_VERSION}-${platform})
set(dist_dir  ${NETHER_PACKAGE_DIR}/${dist_name})
add_custom_target(package_runtime
    COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nether_check_config}
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip
    COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir}/docs ${dist_dir}/examples
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:nether_runtime> $<TARGET_FILE:nether_player> ${dist_dir}
    COMMAND ${CMAKE_COMMAND} -E copy ${NETHER_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/LICENSE ${dist_dir}/LICENSE.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/docs/runtime-readme.md ${dist_dir}/README.md
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/docs/lua-api.md ${dist_dir}/docs/lua-api.md
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/engine/lua/types/nether.d.luau ${dist_dir}/docs/nether.d.luau
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/games/lua_demo ${dist_dir}/examples/lua_demo
    COMMAND ${CMAKE_COMMAND} -E rm -f ${dist_dir}/examples/lua_demo/CMakeLists.txt
    COMMAND ${CMAKE_COMMAND} -E chdir ${NETHER_PACKAGE_DIR} ${CMAKE_COMMAND} -E tar cf ${dist_name}.zip --format=zip ${dist_name}
    COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
    DEPENDS nether_runtime nether_player
    COMMENT "Packaging the NETHER runtime ${PROJECT_VERSION}"
    VERBATIM)
