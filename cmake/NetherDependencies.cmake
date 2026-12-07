# Third-party dependencies, fetched at configure time and pinned by hash.
#
# Everything is built from source and linked statically: that is what console
# ports need, and it keeps PC builds free of DLL shuffling.

include(FetchContent)

# ---- SDL3 -------------------------------------------------------------------
set(SDL_SHARED       OFF CACHE BOOL "" FORCE)
set(SDL_STATIC       ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES     OFF CACHE BOOL "" FORCE)
set(SDL_TESTS        OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL      OFF CACHE BOOL "" FORCE)

FetchContent_Declare(SDL3
    URL      https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.4.22.tar.gz
    URL_HASH SHA256=57f2e10625fcc9190e3393d1c28dc9162e86c72414c50fff679d3e3c3519c349
    DOWNLOAD_EXTRACT_TIMESTAMP ON
)
FetchContent_MakeAvailable(SDL3)

# ---- stb (single-header libraries: image decoding) --------------------------
FetchContent_Declare(stb
    URL      https://github.com/nothings/stb/archive/6b5799bae8a1fe3792691ef4b72ae26434c3e799.tar.gz
    URL_HASH SHA256=87e9ecd2d2e0cb8fa35bf5a93ea6ca3999595ea4f0a4738ed1aac0a34cbd4da9
    DOWNLOAD_EXTRACT_TIMESTAMP ON
)
FetchContent_MakeAvailable(stb)

# ---- glslang (HLSL -> SPIR-V at runtime for shader effects on Vulkan) --------
# Same pin as the host tools' copy. Library only, no exceptions/RTTI (its default).
if(NETHER_SHADER_EFFECTS)
    set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
    set(ENABLE_OPT              OFF CACHE BOOL "" FORCE)  # no SPIRV-Tools dependency
    set(ENABLE_HLSL             ON  CACHE BOOL "" FORCE)
    set(ENABLE_SPVREMAPPER      OFF CACHE BOOL "" FORCE)
    set(GLSLANG_TESTS           OFF CACHE BOOL "" FORCE)
    set(GLSLANG_ENABLE_INSTALL  OFF CACHE BOOL "" FORCE)
    set(BUILD_EXTERNAL          OFF CACHE BOOL "" FORCE)
    set(ENABLE_EXCEPTIONS       OFF CACHE BOOL "" FORCE)
    set(ENABLE_RTTI             OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS       OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(glslang
        URL      https://github.com/KhronosGroup/glslang/archive/refs/tags/16.7.0.tar.gz
        URL_HASH SHA256=68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SYSTEM
    )
    FetchContent_MakeAvailable(glslang)
endif()

# ---- SPIRV-Cross (SPIR-V -> MSL at runtime for shader effects on Metal) ------
# Same pin as the host tools' copy. Errors become assertions: no exceptions in
# the engine, and it only ever sees SPIR-V that glslang produced. No RTTI used.
if(NETHER_SHADER_EFFECTS AND NETHER_SHADERS_MSL)
    set(SPIRV_CROSS_EXCEPTIONS_TO_ASSERTIONS ON  CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_CLI             OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_TESTS    OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_HLSL     OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_CPP      OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_REFLECT  OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_C_API    OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_ENABLE_UTIL     OFF CACHE BOOL "" FORCE)
    set(SPIRV_CROSS_SKIP_INSTALL    ON  CACHE BOOL "" FORCE)
    FetchContent_Declare(spirv_cross
        URL      https://github.com/KhronosGroup/SPIRV-Cross/archive/refs/tags/vulkan-sdk-1.4.363.0.tar.gz
        URL_HASH SHA256=f708982e88b763ef5b0394ed468fc2c3628f68cdab89f2e7a946cd628c04e721
        DOWNLOAD_EXTRACT_TIMESTAMP ON
        SYSTEM
    )
    FetchContent_MakeAvailable(spirv_cross)
    foreach(t spirv-cross-core spirv-cross-glsl spirv-cross-msl)
        target_compile_options(${t} PRIVATE $<$<COMPILE_LANG_AND_ID:CXX,AppleClang,Clang,GNU>:-fno-exceptions>)
    endforeach()
endif()

# ---- Box2D v3 (nether::physics: collision and physics) ------------------------
# C17, MIT. Its memory goes through nether::mem (b2SetAllocator in physics.cpp).
set(BOX2D_SAMPLES           OFF CACHE BOOL "" FORCE)
set(BOX2D_UNIT_TESTS        OFF CACHE BOOL "" FORCE)
set(BOX2D_BENCHMARKS        OFF CACHE BOOL "" FORCE)
set(BOX2D_DOCS              OFF CACHE BOOL "" FORCE)
set(BOX2D_VALIDATE          OFF CACHE BOOL "" FORCE)
set(BOX2D_PROFILE           OFF CACHE BOOL "" FORCE)
set(BOX2D_SANITIZE          OFF CACHE BOOL "" FORCE)
FetchContent_Declare(box2d
    URL      https://github.com/erincatto/box2d/archive/refs/tags/v3.2.0.tar.gz
    URL_HASH SHA256=ffec747b27a2267016f8d0240d658c82d187fb2271fa0f69fcbe53fbc067180d
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM
)
FetchContent_MakeAvailable(box2d)

# ---- yyjson (JSON: Tiled and LDtk maps) ---------------------------------------
# C, MIT. Allocates through nether::mem (a yyjson_alc in tilemap.cpp).
set(YYJSON_INSTALL      OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_TESTS  OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_MISC   OFF CACHE BOOL "" FORCE)
set(YYJSON_BUILD_DOC    OFF CACHE BOOL "" FORCE)
FetchContent_Declare(yyjson
    URL      https://github.com/ibireme/yyjson/archive/refs/tags/0.13.0.tar.gz
    URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM
)
FetchContent_MakeAvailable(yyjson)

# ---- Dear ImGui (development tools only: nether::devui, linked by the `nether` dev
# command, never by nether_player or shipped games). Core + the SDL3 platform backend;
# the renderer is ours (engine/devui, SDL_GPU with the engine's sprite shaders), so no
# prebuilt shader blobs come in.
FetchContent_Declare(imgui
    URL      https://github.com/ocornut/imgui/archive/refs/tags/v1.93.1.tar.gz
    URL_HASH SHA256=ab054563b427b32d3096a1bd975813d355aaabecfeb537f13cfda9d1dedfe2af
    DOWNLOAD_EXTRACT_TIMESTAMP ON
)
FetchContent_MakeAvailable(imgui)
add_library(nether_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp)
target_include_directories(nether_imgui SYSTEM PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(nether_imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS IMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
target_link_libraries(nether_imgui PUBLIC SDL3::SDL3-static)
set_target_properties(nether_imgui PROPERTIES EXCLUDE_FROM_ALL ON)
if(NETHER_STATIC_CRT)
    set_target_properties(nether_imgui PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---- Luau (scripting; used by nether::lua) ------------------------------------
set(LUAU_BUILD_CLI   OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB   OFF CACHE BOOL "" FORCE)

FetchContent_Declare(luau SYSTEM
    URL      https://github.com/luau-lang/luau/archive/refs/tags/0.749.tar.gz
    URL_HASH SHA256=ba0305786382ea428a79cf6db3a89fef7ae56e129e188cd7d0d791949c21f031
    DOWNLOAD_EXTRACT_TIMESTAMP ON
)
FetchContent_MakeAvailable(luau)

# The VM reports script errors with longjmp instead of C++ exceptions, so a
# shipped game (which loads precompiled bytecode) needs no exception support.
target_compile_definitions(Luau.VM PRIVATE LUA_USE_LONGJMP=1)
# The source compiler and the type checker (`nether check`, in the dev runtime only)
# use exceptions internally (they catch their own), so re-enable them there:
# NetherOptions strips /EHsc from the global flags.
foreach(t Luau.Common Luau.Ast Luau.Bytecode Luau.Compiler Luau.Config Luau.Analysis)
    get_target_property(_type ${t} TYPE)
    if(MSVC AND NOT _type STREQUAL "INTERFACE_LIBRARY")
        target_compile_options(${t} PRIVATE /EHsc)
    endif()
endforeach()
# Luau's type checker has a few set-but-unused locals that clang reports; not ours to fix.
target_compile_options(Luau.Analysis PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wno-unused-but-set-variable>)
# GCC 12+ false positives in Luau's sources (std::string -Wrestrict, a GC array
# bounds check), visible in optimized builds. Third-party: not ours to fix.
foreach(t Luau.VM Luau.Ast Luau.Compiler Luau.Analysis)
    if(TARGET ${t})
        target_compile_options(${t} PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-restrict -Wno-array-bounds>)
    endif()
endforeach()
# Parts of Luau games don't use (type checker, JIT, CLI helpers): only built on request.
foreach(t Luau.Analysis Luau.CodeGen Luau.Require Luau.Config Luau.CLI.lib Luau.Inliner isocline)
    if(TARGET ${t})
        set_target_properties(${t} PROPERTIES EXCLUDE_FROM_ALL ON)
    endif()
endforeach()

# ---- Default font: ProggyClean (MIT, Tristan Grimmer), embedded in the engine
set(NETHER_DEFAULT_FONT ${CMAKE_BINARY_DIR}/_deps/fonts/ProggyClean.ttf)
file(DOWNLOAD
    https://raw.githubusercontent.com/bluescan/proggyfonts/139ec08a38096161291792313ef5803fc4f0e37b/ProggyOriginal/ProggyClean.ttf
    ${NETHER_DEFAULT_FONT}
    EXPECTED_HASH SHA256=527d2a443ce051f93f7e77b855609722b8cb220a9f104b4aa037be5c90b71324)

add_library(nether_stb INTERFACE)
add_library(nether::stb ALIAS nether_stb)
target_include_directories(nether_stb SYSTEM INTERFACE ${stb_SOURCE_DIR})

# ---- Third-party notices shipped with every packaged game -------------------
set(NETHER_THIRD_PARTY_NOTICES ${CMAKE_BINARY_DIR}/THIRD_PARTY_NOTICES.txt CACHE INTERNAL "")
set(_notices "This program uses the following third-party software.\n")
set(_notice_entries
    "NETHER Engine (zlib license)|${CMAKE_CURRENT_LIST_DIR}/../LICENSE"
    "SDL 3 (zlib license)|${sdl3_SOURCE_DIR}/LICENSE.txt"
    "stb: stb_image, stb_truetype, stb_rect_pack, stb_vorbis (MIT / public domain)|${stb_SOURCE_DIR}/LICENSE"
    "Box2D (MIT license)|${box2d_SOURCE_DIR}/LICENSE"
    "yyjson (MIT license)|${yyjson_SOURCE_DIR}/LICENSE"
    "Dear ImGui (MIT license, in the nether developer tool only)|${imgui_SOURCE_DIR}/LICENSE.txt"
    "Luau (MIT license)|${luau_SOURCE_DIR}/LICENSE.txt"
    "Lua (MIT license, Luau is derived from Lua 5.1)|${luau_SOURCE_DIR}/lua_LICENSE.txt"
    "ProggyClean font (MIT license)|${CMAKE_CURRENT_LIST_DIR}/licenses/ProggyClean.txt")
if(NETHER_SHADER_EFFECTS)
    list(APPEND _notice_entries "glslang (BSD-3-Clause and others, as listed below)|${glslang_SOURCE_DIR}/LICENSE.txt")
    if(NETHER_SHADERS_MSL)
        list(APPEND _notice_entries "SPIRV-Cross (Apache License 2.0)|${spirv_cross_SOURCE_DIR}/LICENSE")
    endif()
endif()
foreach(_entry IN LISTS _notice_entries)
    string(REPLACE "|" ";" _parts "${_entry}")
    list(GET _parts 0 _title)
    list(GET _parts 1 _file)
    file(READ ${_file} _text)
    string(APPEND _notices "\n==============================================================================\n${_title}\n==============================================================================\n\n${_text}\n")
endforeach()
file(WRITE ${NETHER_THIRD_PARTY_NOTICES} "${_notices}")
