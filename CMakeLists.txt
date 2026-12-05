cmake_minimum_required(VERSION 3.26)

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
