add_library(nether_engine STATIC
    src/app.cpp
    src/audio/audio.cpp
    src/audio/stb_vorbis_impl.c
    src/core/fs.cpp
    src/core/json.cpp
    src/core/memory.cpp
    src/core/save.cpp
    src/gfx/animation.cpp
    src/gfx/draw.cpp
    src/gfx/effect.cpp
    src/gfx/effect_spirv.cpp
    src/gfx/effect_msl.cpp
    $<IF:$<PLATFORM_ID:Windows>,src/gfx/effect_dxbc_win32.cpp,src/gfx/effect_dxbc_none.cpp>
    src/gfx/font.cpp
    src/gfx/gfx.cpp
    src/gfx/stb_image_impl.cpp
    src/gfx/stb_truetype_impl.cpp
    src/gfx/texture.cpp
    src/input/input.cpp
    src/physics/physics.cpp
    src/tilemap/tilemap.cpp
)
add_library(nether::engine ALIAS nether_engine)

target_include_directories(nether_engine
    PUBLIC  include
    PRIVATE src
)

# SDL is public: engine headers include SDL headers, and games may use SDL_GPU
# directly for things the engine doesn't wrap yet.
target_link_libraries(nether_engine
    PUBLIC  SDL3::SDL3-static
    PRIVATE nether::options nether::stb box2d::box2d yyjson
)

target_compile_definitions(nether_engine PRIVATE
    NETHER_SHADERS_DXIL=${NETHER_SHADERS_DXIL}
    NETHER_SHADERS_MSL=$<BOOL:${NETHER_SHADERS_MSL}>
    NETHER_SHADER_EFFECTS=$<BOOL:${NETHER_SHADER_EFFECTS}>)
if(NETHER_SHADER_EFFECTS)
    target_link_libraries(nether_engine PRIVATE glslang::glslang glslang::glslang-default-resource-limits)
    if(NETHER_SHADERS_MSL)
        target_link_libraries(nether_engine PRIVATE spirv-cross-msl)
    endif()
endif()

nether_add_shaders(nether_engine
    SOURCES
        shaders/sprite.vert.hlsl
        shaders/sprite.frag.hlsl
)

nether_embed_file(nether_engine FILE ${NETHER_DEFAULT_FONT} SYMBOL nether_default_font)
