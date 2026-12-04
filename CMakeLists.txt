cmake_minimum_required(VERSION 3.25)

project(NovaEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# All executables land in one folder per config: build/<preset>/bin/<Config>/
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

list(APPEND CMAKE_MODULE_PATH ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

option(NOVA_BUILD_GAMES "Build the games under games/" ON)

include(NovaOptions)       # compiler flags shared by engine + games (no exceptions / RTTI)
include(NovaDependencies)  # SDL3 and other third-party code
include(NovaGame)          # nova_add_game()

add_subdirectory(engine)

if(NOVA_BUILD_GAMES)
    add_subdirectory(games/sandbox)
endif()
