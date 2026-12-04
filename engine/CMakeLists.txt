add_library(nova_engine STATIC
    src/app.cpp
    src/core/memory.cpp
    src/gfx/gfx.cpp
)
add_library(nova::engine ALIAS nova_engine)

target_include_directories(nova_engine
    PUBLIC  include
    PRIVATE src
)

# SDL is public: engine headers include SDL headers, and games may use SDL_GPU
# directly for things the engine doesn't wrap yet.
target_link_libraries(nova_engine
    PUBLIC  SDL3::SDL3-static
    PRIVATE nova::options
)
