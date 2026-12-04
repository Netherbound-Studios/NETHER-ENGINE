# nova_add_game(<name> SOURCES <files...>)
#
# Creates a game executable linked against the engine. The engine owns the
# program entry point (SDL main callbacks); the game only implements nova_main().

set(NOVA_ENTRY_SOURCE ${CMAKE_CURRENT_LIST_DIR}/../engine/src/entry/main.cpp)

function(nova_add_game name)
    cmake_parse_arguments(ARG "" "" "SOURCES" ${ARGN})

    add_executable(${name} ${ARG_SOURCES} ${NOVA_ENTRY_SOURCE})
    target_link_libraries(${name} PRIVATE nova::engine nova::options)

    set_target_properties(${name} PROPERTIES
        # Debug keeps a console window for logs; other configs are windowed apps.
        WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
        VS_DEBUGGER_WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
endfunction()
