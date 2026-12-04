# Build options shared by the engine and every game.
#
# Console toolchains expect (or strongly prefer) code built without C++ exceptions
# and RTTI, so we turn both off from day one rather than retrofitting later.

# CMake's default MSVC flags include /EHsc and /GR; strip them so ours win cleanly.
if(MSVC)
    string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    string(REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

add_library(nova_options INTERFACE)
add_library(nova::options ALIAS nova_options)

if(MSVC)
    target_compile_options(nova_options INTERFACE
        /W4
        /permissive-
        /utf-8
        /Zc:preprocessor     # standard preprocessor (needed for __VA_OPT__)
        /Zc:__cplusplus
        $<$<COMPILE_LANGUAGE:CXX>:/GR- /EHs-c->
        /MP
    )
    target_compile_definitions(nova_options INTERFACE
        _HAS_EXCEPTIONS=0
        _CRT_SECURE_NO_WARNINGS
    )
else()
    target_compile_options(nova_options INTERFACE
        -Wall -Wextra -Wpedantic
        $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>
    )
endif()

target_compile_definitions(nova_options INTERFACE
    $<$<CONFIG:Debug>:NOVA_DEBUG=1>
)
