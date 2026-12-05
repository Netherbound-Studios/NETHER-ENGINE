cmake_minimum_required(VERSION 3.26)

# CMake 3.29+: no repeated static libraries on link lines when the linker
# doesn't need them (Apple's ld warns "ignoring duplicate libraries").
if(POLICY CMP0156)
    cmake_policy(SET CMP0156 NEW)
    set(CMAKE_POLICY_DEFAULT_CMP0156 NEW)
endif()

# macOS: the oldest version the exes run on (must be set before project()).
# Without it clang targets the build machine's macOS. -DCMAKE_OSX_DEPLOYMENT_TARGET=x overrides.
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET 11.0 CACHE STRING "Minimum macOS version for NOVA builds" FORCE)
endif()

project(NovaEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static MSVC runtime: shipped games need no VC++ redistributable installed.
# CMP0091 default makes third-party projects with old cmake_minimum_required honor it too.
option(NOVA_STATIC_CRT "Link the MSVC C/C++ runtime statically" ON)
if(NOVA_STATIC_CRT)
    set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# All executables land in one folder per config: build/<preset>/bin/<Config>/
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# Used as a dependency (FetchContent / add_subdirectory from a game's repo), only
# the libraries and the CMake functions are built; the engine's own games, tests
# and the standalone runtime default to off.
option(NOVA_BUILD_GAMES   "Build the games under games/" ${PROJECT_IS_TOP_LEVEL})
option(NOVA_BUILD_TESTS   "Build the engine tests under tests/" ${PROJECT_IS_TOP_LEVEL})
option(NOVA_BUILD_RUNTIME "Build the standalone nova runtime exe" ${PROJECT_IS_TOP_LEVEL})
# Runtime-compiled 2D shader effects (gfx/effect.h) on Vulkan need glslang in the
# engine (~2 MB). Direct3D 12 uses the system's d3dcompiler instead. Off: effects
# work on D3D12 only. Console toolchains turn it off.
option(NOVA_SHADER_EFFECTS "Build glslang into the engine for shader effects on Vulkan" ON)
# Metal: every shader also embeds MSL, translated from its SPIR-V by SPIRV-Cross
# at build time (and at runtime for effects, with NOVA_SHADER_EFFECTS).
option(NOVA_SHADERS_MSL "Build MSL shaders for SDL_GPU's Metal backend" ${APPLE})

include(NovaOptions)       # compiler flags shared by engine + games (no exceptions / RTTI)
include(NovaDependencies)  # SDL3 and other third-party code
include(NovaShaders)       # nova_add_shaders() + the shader compiler host tool
include(NovaEmbed)         # nova_embed_file()
include(NovaGame)          # nova_add_game()
include(NovaPackage)      # nova_package(): dist folder + zip

add_subdirectory(engine)
add_subdirectory(engine/lua)
if(NOVA_BUILD_RUNTIME OR NOVA_BUILD_TESTS)
    add_subdirectory(runtime)
endif()

if(NOVA_BUILD_GAMES)
    add_subdirectory(games/sandbox)
    add_subdirectory(games/lua_demo)
endif()

if(NOVA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
