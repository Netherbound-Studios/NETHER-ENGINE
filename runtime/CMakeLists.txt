# The runtime for pure-Lua games, as two executables:
#
#   nova.exe         the developer tool: `nova <game folder>` runs a game (F5 reloads),
#                    `nova new` / `nova package` (tools.cpp). A console program, so
#                    print() and errors show in the terminal.
#   nova_player.exe  the same runtime without the tools, windowed: `nova package`
#                    copies it as the shipped game's exe, next to its data.pak.
#
# `package_runtime` zips both with the docs and the demo: the NOVA download, with which
# Lua games need no C++ toolchain. A game that wants its own icon/version info or
# native extensions uses nova_add_lua_game() instead (see games/lua_demo).

nova_add_game(nova_player SOURCES main.cpp PRODUCT "NOVA Game" VERSION ${PROJECT_VERSION})
target_link_libraries(nova_player PRIVATE nova::lua)
nova_link_extensions(nova_player)  # none: pure Lua

# `nova package`'s platform part (see exe_resources.h)
if(WIN32)
    set(_exe_resources exe_resources_win32.cpp exe_layout_flat.cpp)
elseif(APPLE)
    set(_exe_resources exe_resources_macos.cpp)  # <name>.app
elseif(UNIX)
    set(_exe_resources exe_resources_posix.cpp exe_layout_flat.cpp)  # restores the execute bit
else()
    set(_exe_resources exe_resources_none.cpp exe_layout_flat.cpp)
endif()
nova_add_game(nova_runtime SOURCES main.cpp tools.cpp tools.h exe_resources.h ${_exe_resources} PRODUCT "NOVA Runtime" VERSION ${PROJECT_VERSION})
target_link_libraries(nova_runtime PRIVATE nova::lua)
nova_link_extensions(nova_runtime)
target_include_directories(nova_runtime PRIVATE ${PROJECT_SOURCE_DIR}/engine/src/core)  # pak_format.h
# NOVA_REPO: the GitHub repo whose releases `nova update` installs (forks change it)
set(NOVA_REPO "Netherbound-Studios/NOVA-ENGINE" CACHE STRING "GitHub owner/repo that publishes NOVA releases")
target_compile_definitions(nova_runtime PRIVATE NOVA_RUNTIME_TOOLS=1 NOVA_RUNTIME_VERSION="${PROJECT_VERSION}" NOVA_REPO="${NOVA_REPO}")
set_target_properties(nova_runtime PROPERTIES
    OUTPUT_NAME nova
    WIN32_EXECUTABLE FALSE  # a console program in every config
    VS_DEBUGGER_COMMAND_ARGUMENTS "${PROJECT_SOURCE_DIR}/games/lua_demo")

# `nova check`: the Luau type checker with the API definitions. Luau.Analysis
# uses exceptions, so this part is its own library built with them on (not with
# nova::options); nova_player and shipped games never link it.
add_library(nova_luau_check_lib STATIC ${PROJECT_SOURCE_DIR}/tools/luau_check/luau_check.cpp)
target_include_directories(nova_luau_check_lib PUBLIC ${PROJECT_SOURCE_DIR}/tools/luau_check)
target_link_libraries(nova_luau_check_lib PRIVATE Luau.Analysis)
if(MSVC)
    target_compile_options(nova_luau_check_lib PRIVATE /W4 /utf-8 /EHsc)
    target_link_options(nova_runtime PRIVATE /STACK:8388608)  # the type checker recurses deeply
endif()
target_link_libraries(nova_runtime PRIVATE nova_luau_check_lib)
nova_embed_file(nova_runtime FILE ${PROJECT_SOURCE_DIR}/engine/lua/types/nova.d.luau SYMBOL nova_definitions)
if(APPLE)  # the packaged .app's icon when conf.luau has none, and its LSMinimumSystemVersion
    nova_embed_file(nova_runtime FILE ${NOVA_DEFAULT_ICON} SYMBOL nova_default_icon)
    target_compile_definitions(nova_runtime PRIVATE NOVA_MACOS_MIN_VERSION="${CMAKE_OSX_DEPLOYMENT_TARGET}")
endif()
# `nova package` copies these from next to nova.exe
add_dependencies(nova_runtime nova_player)
add_custom_command(TARGET nova_runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${NOVA_THIRD_PARTY_NOTICES} $<TARGET_FILE_DIR:nova_runtime>/THIRD_PARTY_NOTICES.txt
    VERBATIM)

# ---- the download: dist/NOVA-<version>-<platform>/ + .zip
if(WIN32)
    set(platform windows-x64)
elseif(APPLE)
    set(platform macos)
else()
    set(platform linux-x64)
endif()
set(dist_name NOVA-${PROJECT_VERSION}-${platform})
set(dist_dir  ${NOVA_PACKAGE_DIR}/${dist_name})
add_custom_target(package_runtime
    COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nova_check_config}
    COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip
    COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir}/docs ${dist_dir}/examples
    COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:nova_runtime> $<TARGET_FILE:nova_player> ${dist_dir}
    COMMAND ${CMAKE_COMMAND} -E copy ${NOVA_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/LICENSE ${dist_dir}/LICENSE.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/docs/runtime-readme.md ${dist_dir}/README.md
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/docs/lua-api.md ${dist_dir}/docs/lua-api.md
    COMMAND ${CMAKE_COMMAND} -E copy ${PROJECT_SOURCE_DIR}/engine/lua/types/nova.d.luau ${dist_dir}/docs/nova.d.luau
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${PROJECT_SOURCE_DIR}/games/lua_demo ${dist_dir}/examples/lua_demo
    COMMAND ${CMAKE_COMMAND} -E rm -f ${dist_dir}/examples/lua_demo/CMakeLists.txt
    COMMAND ${CMAKE_COMMAND} -E chdir ${NOVA_PACKAGE_DIR} ${CMAKE_COMMAND} -E tar cf ${dist_name}.zip --format=zip ${dist_name}
    COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
    DEPENDS nova_runtime nova_player
    COMMENT "Packaging the NOVA runtime ${PROJECT_VERSION}"
    VERBATIM)
