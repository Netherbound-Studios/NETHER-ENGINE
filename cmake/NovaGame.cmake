# nova_add_game(<name> SOURCES <files...> [ASSETS <dir>])
#
# Creates a game executable linked against the engine. The engine owns the
# program entry point (SDL main callbacks); the game only implements nova_main().
# ASSETS: a folder copied next to the executable as "assets/" after each build,
# which is where nova::fs::read_asset looks by default.

set(NOVA_ENTRY_SOURCE ${CMAKE_CURRENT_LIST_DIR}/../engine/src/entry/main.cpp)

function(nova_add_game name)
    cmake_parse_arguments(ARG "" "ASSETS" "SOURCES" ${ARGN})

    add_executable(${name} ${ARG_SOURCES} ${NOVA_ENTRY_SOURCE})
    target_link_libraries(${name} PRIVATE nova::engine nova::options)

    set_target_properties(${name} PROPERTIES
        # Debug keeps a console window for logs; other configs are windowed apps.
        WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
        VS_DEBUGGER_WORKING_DIRECTORY $<TARGET_FILE_DIR:${name}>
    )

    if(ARG_ASSETS)
        get_filename_component(assets_dir ${ARG_ASSETS} ABSOLUTE)
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${assets_dir} $<TARGET_FILE_DIR:${name}>/assets
            COMMENT "Copying ${name} assets"
            VERBATIM)
    endif()
endfunction()
