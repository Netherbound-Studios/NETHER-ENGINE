# NETHER host tools: programs that run on the development machine at build time
# (shader compiler, later asset packers).
#
# This is a separate CMake project so it always builds for the HOST, even when
# the engine is cross-compiled for a console. The main build pulls it in with
# ExternalProject (see cmake/NetherShaders.cmake).
#
# Tools are PC-only, so the engine's code rules (no exceptions/RTTI, SDL-only
# platform access) do not apply here.

cmake_minimum_required(VERSION 3.25)
project(NetherTools LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# ---- glslang (HLSL -> SPIR-V), library only: the standalone CLI needs Python.
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(ENABLE_OPT              OFF CACHE BOOL "" FORCE)  # no SPIRV-Tools dependency
set(ENABLE_HLSL             ON  CACHE BOOL "" FORCE)
set(ENABLE_SPVREMAPPER      OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS           OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL  OFF CACHE BOOL "" FORCE)
set(BUILD_EXTERNAL          OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS       OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glslang
    URL      https://github.com/KhronosGroup/glslang/archive/refs/tags/16.7.0.tar.gz
    URL_HASH SHA256=68b6beb0d4575fdac61b0530a46a427993543124f751fd08954048b4bf6ec04e
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    SYSTEM  # its headers are third-party: no /W4 warnings from them
)
FetchContent_MakeAvailable(glslang)

# ---- SPIRV-Cross (SPIR-V -> MSL for Metal). Same pin as the engine's copy.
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

# ---- nether_shaderc ----
add_executable(nether_shaderc shaderc/main.cpp)
target_include_directories(nether_shaderc PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../engine/src/gfx)  # msl_from_spirv.h
target_link_libraries(nether_shaderc PRIVATE glslang::glslang glslang::glslang-default-resource-limits spirv-cross-msl)
if(MSVC)
    target_compile_options(nether_shaderc PRIVATE /W4 /utf-8)
endif()

install(TARGETS nether_shaderc RUNTIME DESTINATION bin)

# ---- Luau compiler (for nether_pak --compile-luau). Same pin as the engine's.
set(LUAU_BUILD_CLI   OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(luau
    URL      https://github.com/luau-lang/luau/archive/refs/tags/0.749.tar.gz
    URL_HASH SHA256=ba0305786382ea428a79cf6db3a89fef7ae56e129e188cd7d0d791949c21f031
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    EXCLUDE_FROM_ALL
    SYSTEM  # third-party headers: no /W4 warnings from them
)
FetchContent_MakeAvailable(luau)
# set-but-unused locals in Luau's type checker that clang reports; not ours to fix
target_compile_options(Luau.Analysis PRIVATE $<$<CXX_COMPILER_ID:AppleClang,Clang,GNU>:-Wno-unused-but-set-variable>)
# GCC 12+ false positives in Luau's sources (std::string -Wrestrict, a GC array
# bounds check), visible in optimized builds. Third-party: not ours to fix.
foreach(t Luau.VM Luau.Ast Luau.Compiler Luau.Analysis)
    if(TARGET ${t})
        target_compile_options(${t} PRIVATE $<$<CXX_COMPILER_ID:GNU>:-Wno-restrict -Wno-array-bounds>)
    endif()
endforeach()

# ---- nether_pak ----
add_executable(nether_pak pak/main.cpp)
target_include_directories(nether_pak PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../engine/src/core)
target_link_libraries(nether_pak PRIVATE Luau.Compiler)
if(MSVC)
    target_compile_options(nether_pak PRIVATE /W4 /utf-8 /EHsc)
endif()

install(TARGETS nether_pak RUNTIME DESTINATION bin)

# ---- nether_luau_check: type-checks Lua games against nether.d.luau (engine tests) ----
add_executable(nether_luau_check luau_check/main.cpp luau_check/luau_check.cpp)
target_link_libraries(nether_luau_check PRIVATE Luau.Analysis)
if(MSVC)
    target_compile_options(nether_luau_check PRIVATE /W4 /utf-8 /EHsc)
    target_link_options(nether_luau_check PRIVATE /STACK:8388608)  # the type checker recurses deeply
endif()
install(TARGETS nether_luau_check RUNTIME DESTINATION bin)
