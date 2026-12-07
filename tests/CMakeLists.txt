# Engine tests. Each test is a plain executable that returns 0 on success
# (77 = skipped, e.g. no GPU).
# Run all: ctest --preset vs-debug

function(nether_add_test name)
    add_executable(${name} ${ARGN})
    # Tests may poke engine internals (src/), not only the public API.
    target_include_directories(${name} PRIVATE ${PROJECT_SOURCE_DIR}/engine/src)
    target_link_libraries(${name} PRIVATE nether::engine nether::options)
    target_compile_definitions(${name} PRIVATE NETHER_SHADERS_DXIL=${NETHER_SHADERS_DXIL})
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES SKIP_RETURN_CODE 77)
endfunction()

nether_add_test(input_test input_test.cpp)
nether_add_test(render_test render_test.cpp)
target_link_libraries(render_test PRIVATE nether::stb)
nether_add_test(audio_test audio_test.cpp)
nether_add_test(physics_test physics_test.cpp)
nether_add_test(tilemap_test tilemap_test.cpp)
nether_add_test(animation_test animation_test.cpp)
target_compile_definitions(animation_test PRIVATE NETHER_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/")
target_compile_definitions(tilemap_test PRIVATE NETHER_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/")
target_compile_definitions(render_test PRIVATE NETHER_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/" NETHER_TEST_FONT_PATH="${NETHER_DEFAULT_FONT}"
    NETHER_TEST_PNG_PATH="${PROJECT_SOURCE_DIR}/games/lua_demo/gfx/ship.png")

nether_add_test(lua_test lua_test.cpp)
target_link_libraries(lua_test PRIVATE nether::lua Luau.VM)
target_compile_definitions(lua_test PRIVATE NETHER_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}/"
    NETHER_TEST_LUA_GAME_DIR="${PROJECT_SOURCE_DIR}/games/lua_demo/"
    NETHER_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/lua_tmp/"
    NETHER_TEST_LUA_API_DOC="${PROJECT_SOURCE_DIR}/docs/lua-api.md"
    NETHER_TEST_LUA_DEFINITIONS="${PROJECT_SOURCE_DIR}/engine/lua/types/nether.d.luau")

# The Lua demo game runs headless-ish for a few frames on the real runtime; a
# script error makes it exit with a failure code.
add_test(NAME lua_demo COMMAND nether_runtime ${PROJECT_SOURCE_DIR}/games/lua_demo --frames 120)
add_test(NAME lua_render COMMAND nether_runtime ${CMAKE_CURRENT_SOURCE_DIR}/lua_render --frames 60)
add_test(NAME physics_demo COMMAND nether_runtime ${PROJECT_SOURCE_DIR}/games/physics_demo --frames 120)
add_test(NAME platformer_demo COMMAND nether_runtime ${PROJECT_SOURCE_DIR}/games/platformer_demo --frames 120)
# the animation editor (ImGui): opens, draws, quits; and writes back what it reads
add_test(NAME animate_smoke COMMAND nether_runtime animate ${CMAKE_CURRENT_SOURCE_DIR}/anim/hero.anim.json --frames 10)
add_test(NAME animate_roundtrip COMMAND ${CMAKE_COMMAND} -DNETHER=$<TARGET_FILE:nether_runtime>
    -DSRC=${CMAKE_CURRENT_SOURCE_DIR} -DTMP=${CMAKE_CURRENT_BINARY_DIR}/animate_tmp -P ${CMAKE_CURRENT_SOURCE_DIR}/animate_roundtrip.cmake)

nether_add_test(fs_test fs_test.cpp)
target_compile_definitions(fs_test PRIVATE NETHER_TEST_TMP_DIR="${CMAKE_CURRENT_BINARY_DIR}/fs_tmp/")

# Native extensions end to end: one built into a Lua game, one for a platform that
# doesn't exist (left out; the script checks it is nil).
nether_add_extension(sample SOURCES ext_game/sample_ext.cpp)
nether_add_extension(nowhere SOURCES ext_game/nowhere_ext.cpp PLATFORMS NoSuchSystem)
# EXTENSIONS before other keywords on purpose: the list must stop at PRODUCT.
nether_add_lua_game(ext_game FOLDER ext_game/game EXTENSIONS sample nowhere PRODUCT "Ext Game")
add_test(NAME ext_game COMMAND ext_game ${CMAKE_CURRENT_SOURCE_DIR}/ext_game/game --frames 30)

# The runtime's tools, the way a Lua developer uses them: nether new -> run it ->
# nether package -> run the packaged game (nether_player + data.pak, no game folder).
set(rt_tmp ${CMAKE_CURRENT_BINARY_DIR}/runtime_tmp)
add_test(NAME runtime_clean COMMAND ${CMAKE_COMMAND} -E rm -rf ${rt_tmp})
add_test(NAME runtime_new COMMAND nether_runtime new ${rt_tmp}/starter)
add_test(NAME runtime_new_no_overwrite COMMAND nether_runtime new ${rt_tmp}/starter)
add_test(NAME runtime_new_runs COMMAND nether_runtime ${rt_tmp}/starter --frames 30)
add_test(NAME runtime_package COMMAND nether_runtime package ${rt_tmp}/starter --out ${rt_tmp}/dist --name Starter)
if(APPLE)  # nether package makes Starter.app
    add_test(NAME runtime_packaged_runs COMMAND ${rt_tmp}/dist/Starter/Starter.app/Contents/MacOS/Starter --frames 30)
else()
    add_test(NAME runtime_packaged_runs COMMAND ${rt_tmp}/dist/Starter/Starter${CMAKE_EXECUTABLE_SUFFIX} --frames 30)
endif()
add_test(NAME runtime_package_script_error COMMAND nether_runtime package ${CMAKE_CURRENT_SOURCE_DIR}/runtime_bad --out ${rt_tmp}/dist)
add_test(NAME runtime_help COMMAND nether_runtime --help)
set_tests_properties(runtime_clean PROPERTIES FIXTURES_SETUP rt_clean)
set_tests_properties(runtime_new PROPERTIES FIXTURES_REQUIRED rt_clean FIXTURES_SETUP rt_game)
set_tests_properties(runtime_new_no_overwrite runtime_new_runs PROPERTIES FIXTURES_REQUIRED rt_game)
set_tests_properties(runtime_new_no_overwrite runtime_package_script_error PROPERTIES WILL_FAIL TRUE)
set_tests_properties(runtime_package PROPERTIES FIXTURES_REQUIRED rt_game FIXTURES_SETUP rt_packaged)
set_tests_properties(runtime_packaged_runs PROPERTIES FIXTURES_REQUIRED rt_packaged)
set_tests_properties(runtime_help PROPERTIES PASS_REGULAR_EXPRESSION "nether package")
# conf.luau's icon/version/company become the packaged exe's resources (Windows)
add_test(NAME runtime_package_icon COMMAND nether_runtime package ${CMAKE_CURRENT_SOURCE_DIR}/runtime_icon --out ${rt_tmp}/dist)
set_tests_properties(runtime_package_icon PROPERTIES FIXTURES_REQUIRED rt_clean FIXTURES_SETUP rt_icon)
if(WIN32)
    add_test(NAME runtime_package_icon_resources COMMAND powershell -NoProfile -Command
        "$v = (Get-Item '${rt_tmp}/dist/IconTest/IconTest.exe').VersionInfo; Add-Type -AssemblyName System.Drawing; $i = [System.Drawing.Icon]::ExtractAssociatedIcon('${rt_tmp}/dist/IconTest/IconTest.exe').ToBitmap(); \"$($v.FileVersion)|$($v.ProductName)|$($v.CompanyName)|$($v.FileMajorPart).$($v.FileMinorPart).$($v.FileBuildPart)|$($i.GetPixel(0,0).A)|$($i.GetPixel(16,16).A)\"")
    # the ship icon: transparent corner, opaque middle
    set_tests_properties(runtime_package_icon_resources PROPERTIES FIXTURES_REQUIRED rt_icon
        PASS_REGULAR_EXPRESSION "2\.3\.4\|Icon Test\|NETHER Tests\|2\.3\.4\|0\|255")
endif()
if(APPLE)  # a valid Info.plist with conf.luau's values, the icon, and a sealed signature
    set(icon_app ${rt_tmp}/dist/IconTest/IconTest.app)
    add_test(NAME runtime_package_icon_bundle COMMAND sh -c
        "plutil -lint '${icon_app}/Contents/Info.plist' >/dev/null && codesign --verify --strict '${icon_app}' && test -s '${icon_app}/Contents/Resources/icon.icns' && plutil -extract CFBundleShortVersionString raw '${icon_app}/Contents/Info.plist' && plutil -extract CFBundleIdentifier raw '${icon_app}/Contents/Info.plist'")
    set_tests_properties(runtime_package_icon_bundle PROPERTIES FIXTURES_REQUIRED rt_icon
        PASS_REGULAR_EXPRESSION "2\\.3\\.4\ncom\\.")
endif()

# nether.d.luau (the API's type definitions for editors) stays valid and usable:
# the demo, the starter from `nether new` and an API workout type-check cleanly
# with both Luau solvers; a script with mistakes doesn't.
if(NETHER_LUAU_CHECK_EXE)
    set(nether_defs ${PROJECT_SOURCE_DIR}/engine/lua/types/nether.d.luau)
    add_test(NAME types_demo COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${PROJECT_SOURCE_DIR}/games/lua_demo)
    add_test(NAME types_physics_demo COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${PROJECT_SOURCE_DIR}/games/physics_demo)
    add_test(NAME types_platformer_demo COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${PROJECT_SOURCE_DIR}/games/platformer_demo)
    add_test(NAME types_demo_old_solver COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} --solver=old ${PROJECT_SOURCE_DIR}/games/lua_demo)
    add_test(NAME types_good COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${CMAKE_CURRENT_SOURCE_DIR}/luau_check/good)
    add_test(NAME types_good_old_solver COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} --solver=old ${CMAKE_CURRENT_SOURCE_DIR}/luau_check/good)
    add_test(NAME types_bad COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${CMAKE_CURRENT_SOURCE_DIR}/luau_check/bad)
    add_test(NAME types_starter COMMAND ${NETHER_LUAU_CHECK_EXE} --definitions ${nether_defs} ${rt_tmp}/starter)
    set_tests_properties(types_bad PROPERTIES WILL_FAIL TRUE)
    set_tests_properties(types_starter PROPERTIES FIXTURES_REQUIRED rt_game)
endif()
