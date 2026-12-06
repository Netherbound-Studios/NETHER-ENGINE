# Build options shared by the engine and every game.
#
# Console toolchains expect (or strongly prefer) code built without C++ exceptions
# and RTTI, so we turn both off from day one rather than retrofitting later.

# CMake's default MSVC flags include /EHsc and /GR; strip them so ours win cleanly.
if(MSVC)
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

add_library(nether_options INTERFACE)
add_library(nether::options ALIAS nether_options)

if(MSVC)
    target_compile_options(nether_options INTERFACE
        /W4
        /permissive-
        /utf-8
        /Zc:preprocessor     # standard preprocessor (needed for __VA_OPT__)
        /Zc:__cplusplus
        $<$<COMPILE_LANGUAGE:CXX>:/GR- /EHs-c->
        /MP
    )
    target_compile_definitions(nether_options INTERFACE
        _HAS_EXCEPTIONS=0
        _CRT_SECURE_NO_WARNINGS
    )
else()
    target_compile_options(nether_options INTERFACE
        -Wall -Wextra -Wpedantic
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
    )
endif()

target_compile_definitions(nether_options INTERFACE
    $<$<CONFIG:Debug>:NETHER_DEBUG=1>
)

target_compile_features(nether_options INTERFACE cxx_std_20)

# nether_project_defaults()
#
# For a game that pulls the engine in as a dependency (FetchContent /
# add_subdirectory): call it in the game's top-level CMakeLists after the engine
# is available. A macro, so it sets the game's own scope like the engine's root
# CMakeLists sets the engine's: no /EHsc or /GR in the default flags (nether::options
# turns exceptions and RTTI off), the static MSVC runtime, and executables in
# build/<preset>/bin/<Config>/.
macro(nether_project_defaults)
    if(POLICY CMP0156)  # see the engine's CMakeLists: no duplicate-library warnings from Apple's ld
        cmake_policy(SET CMP0156 NEW)
    endif()
    if(MSVC)
        string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
        string(REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    endif()
    set(CMAKE_CXX_STANDARD 20)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
    if(NETHER_STATIC_CRT)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
    if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
        set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
    endif()
endmacro()
