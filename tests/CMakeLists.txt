# Engine tests. Each test is a plain executable that returns 0 on success
# (77 = skipped, e.g. no GPU).
# Run all: ctest --preset vs-debug

function(nova_add_test name)
    add_executable(${name} ${ARGN})
    # Tests may poke engine internals (src/), not only the public API.
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
    target_link_libraries(${name} PRIVATE nova::engine nova::options)
    target_compile_definitions(${name} PRIVATE NOVA_SHADERS_DXIL=${NOVA_SHADERS_DXIL})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
endfunction()

nova_add_test(input_test input_test.cpp)
nova_add_test(render_test render_test.cpp)
target_link_libraries(render_test PRIVATE nova::stb)
nova_add_test(audio_test audio_test.cpp)
target_compile_definitions(render_test PRIVATE NOVA_TEST_FONT_PATH="${NOVA_DEFAULT_FONT}"
    NOVA_TEST_PNG_PATH="${PROJECT_SOURCE_DIR}/games/lua_demo/gfx/ship.png")

nova_add_test(lua_test lua_test.cpp)
target_link_libraries(lua_test PRIVATE nova::lua Luau.VM)
target_compile_definitions(lua_test PRIVATE NOVA_TEST_LUA_GAME_DIR="${PROJECT_SOURCE_DIR}/games/lua_demo/"
    NOVA_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/lua_tmp/"
    NOVA_TEST_LUA_API_DOC="${PROJECT_SOURCE_DIR}/docs/lua-api.md")

# The Lua demo game runs headless-ish for a few frames on the real runtime; a
# script error makes it exit with a failure code.
add_test(NAME lua_demo COMMAND nova_runtime ${PROJECT_SOURCE_DIR}/games/lua_demo --frames 120)
add_test(NAME lua_render COMMAND nova_runtime ${CMAKE_CURRENT_SOURCE_DIR}/lua_render --frames 60)

nova_add_test(fs_test fs_test.cpp)
target_compile_definitions(fs_test PRIVATE NOVA_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/fs_tmp/")

# Native extensions end to end: one built into a Lua game, one for a platform that
# doesn't exist (left out; the script checks it is nil).
nova_add_extension(sample SOURCES ext_game/sample_ext.cpp)
nova_add_extension(nowhere SOURCES ext_game/nowhere_ext.cpp PLATFORMS NoSuchSystem)
# EXTENSIONS before other keywords on purpose: the list must stop at PRODUCT.
nova_add_lua_game(ext_game FOLDER ext_game/game EXTENSIONS sample nowhere PRODUCT "Ext Game")
add_test(NAME ext_game COMMAND ext_game ${CMAKE_CURRENT_SOURCE_DIR}/ext_game/game --frames 30)

# The runtime's tools, the way a Lua developer uses them: nova new -> run it ->
# nova package -> run the packaged game (nova_player + data.pak, no game folder).
set(rt_tmp ${CMAKE_CURRENT_BINARY_DIR}/runtime_tmp)
add_test(NAME runtime_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${rt_tmp})
add_test(NAME runtime_new COMMAND nova_runtime new ${rt_tmp}/starter)
add_test(NAME runtime_new_no_overwrite COMMAND nova_runtime new ${rt_tmp}/starter)
add_test(NAME runtime_new_runs COMMAND nova_runtime ${rt_tmp}/starter --frames 30)
add_test(NAME runtime_package COMMAND nova_runtime package ${rt_tmp}/starter --out ${rt_tmp}/dist --name Starter)
add_test(NAME runtime_packaged_runs COMMAND ${rt_tmp}/dist/Starter/Starter${CMAKE_EXECUTABLE_SUFFIX} --frames 30)
add_test(NAME runtime_package_script_error COMMAND nova_runtime package ${CMAKE_CURRENT_SOURCE_DIR}/runtime_bad --out ${rt_tmp}/dist)
add_test(NAME runtime_help COMMAND nova_runtime --help)
set_tests_properties(runtime_clean PROPERTIES FIXTURES_SETUP rt_clean)
set_tests_properties(runtime_new PROPERTIES FIXTURES_REQUIRED rt_clean FIXTURES_SETUP rt_game)
set_tests_properties(runtime_new_no_overwrite runtime_new_runs PROPERTIES FIXTURES_REQUIRED rt_game)
set_tests_properties(runtime_new_no_overwrite runtime_package_script_error PROPERTIES WILL_FAIL TRUE)
set_tests_properties(runtime_package PROPERTIES FIXTURES_REQUIRED rt_game FIXTURES_SETUP rt_packaged)
set_tests_properties(runtime_packaged_runs PROPERTIES FIXTURES_REQUIRED rt_packaged)
set_tests_properties(runtime_help PROPERTIES PASS_REGULAR_EXPRESSION "nova package")
