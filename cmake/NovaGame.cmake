# nova_add_game(<name> SOURCES <files...> [ASSETS <dir>]
#               [PRODUCT <display name>] [VERSION <x.y.z>] [COMPANY <text>]
#               [COPYRIGHT <text>] [ICON <file.ico>])
#
# Creates a game executable linked against the engine. The engine owns the
# program entry point (SDL main callbacks); the game only implements nova_main().
# ASSETS: a folder copied next to the executable as "assets/" after each build,
# which is where nova::fs::read_asset looks by default in development. Packaged
# builds read the same files from data.pak instead (see NovaPackage.cmake).
# PRODUCT/VERSION/COMPANY/COPYRIGHT/ICON go into the Windows exe resources
# (Explorer icon, Properties > Details) and name the packaged build.
#
# nova_add_lua_game(<name> FOLDER <dir> [PRODUCT ...] [VERSION ...] ...)
#
# A pure-Lua game: the generic runtime (runtime/main.cpp) built as its own
# executable with the game's name, icon and version, running FOLDER
# (main.luau, conf.luau and assets).

# Cache (INTERNAL) so the functions below also work when called from a project
# that pulls the engine in with add_subdirectory / FetchContent: functions run in
# the caller's scope, where the engine's normal variables are not visible.
set(NOVA_ENTRY_SOURCE   ${CMAKE_CURRENT_LIST_DIR}/../engine/src/entry/main.cpp CACHE INTERNAL "")
set(NOVA_RUNTIME_SOURCE ${CMAKE_CURRENT_LIST_DIR}/../runtime/main.cpp CACHE INTERNAL "")
set(NOVA_DEFAULT_ICON   ${CMAKE_CURRENT_LIST_DIR}/../engine/resources/nova.ico CACHE INTERNAL "")
set(NOVA_RC_TEMPLATE    ${CMAKE_CURRENT_LIST_DIR}/nova_game.rc.in CACHE INTERNAL "")

function(nova_add_game name)
    cmake_parse_arguments(ARG "" "ASSETS;PRODUCT;VERSION;COMPANY;COPYRIGHT;ICON" "SOURCES" ${ARGN})
    if(NOT ARG_PRODUCT)
        set(ARG_PRODUCT ${name})
    endif()
    if(NOT ARG_VERSION)
        set(ARG_VERSION 0.1.0)
    endif()
    if(NOT ARG_VERSION MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
        message(FATAL_ERROR "nova_add_game(${name}): VERSION must look like 1.2.3, got '${ARG_VERSION}'")
    endif()
    set(NOVA_RC_V0 ${CMAKE_MATCH_1})
    set(NOVA_RC_V1 ${CMAKE_MATCH_2})
    set(NOVA_RC_V2 ${CMAKE_MATCH_3})

    add_executable(${name} ${ARG_SOURCES} ${NOVA_ENTRY_SOURCE})
    target_link_libraries(${name} PRIVATE nova::engine nova::options)

    if(NOVA_STATIC_CRT)  # match the engine (the variable may not reach this scope)
        set_target_properties(${name} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()

    set_target_properties(${name} PROPERTIES
        # Debug keeps a console window for logs; other configs are windowed apps.
        WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
        VS_DEBUGGER_WORKING_DIRECTORY $<TARGET_FILE_DIR:${name}>
        NOVA_PRODUCT "${ARG_PRODUCT}"
        NOVA_VERSION "${ARG_VERSION}"
    )

    if(WIN32)
        if(ARG_ICON)
            get_filename_component(NOVA_RC_ICON ${ARG_ICON} ABSOLUTE)
        else()
            get_filename_component(NOVA_RC_ICON ${NOVA_DEFAULT_ICON} ABSOLUTE)
        endif()
        string(REPLACE " " "" NOVA_RC_FILE "${ARG_PRODUCT}")
        set(NOVA_RC_PRODUCT   "${ARG_PRODUCT}")
        set(NOVA_RC_VERSION   "${ARG_VERSION}")
        set(NOVA_RC_COMPANY   "${ARG_COMPANY}")
        set(NOVA_RC_COPYRIGHT "${ARG_COPYRIGHT}")
        set(rc ${CMAKE_CURRENT_BINARY_DIR}/${name}_resources.rc)
        configure_file(${NOVA_RC_TEMPLATE} ${rc} @ONLY)
        target_sources(${name} PRIVATE ${rc})
    endif()

    if(ARG_ASSETS)
        get_filename_component(assets_dir ${ARG_ASSETS} ABSOLUTE)
        set_target_properties(${name} PROPERTIES NOVA_ASSETS_DIR ${assets_dir})
        add_custom_command(TARGET ${name} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different ${assets_dir} $<TARGET_FILE_DIR:${name}>/assets
            COMMENT "Copying ${name} assets"
            VERBATIM)
    endif()
endfunction()

function(nova_add_lua_game name)
    cmake_parse_arguments(ARG "" "FOLDER" "" ${ARGN})
    if(NOT ARG_FOLDER)
        message(FATAL_ERROR "nova_add_lua_game(${name}): FOLDER is required")
    endif()
    nova_add_game(${name} SOURCES ${NOVA_RUNTIME_SOURCE} ASSETS ${ARG_FOLDER} ${ARG_UNPARSED_ARGUMENTS})
    target_link_libraries(${name} PRIVATE nova::lua)
    # Debugging from Visual Studio runs the source folder itself (not the copy next
    # to the exe): edits show up on F5-reload, and dev tools (nova.dev) can write there.
    get_filename_component(folder_abs ${ARG_FOLDER} ABSOLUTE)
    set_target_properties(${name} PROPERTIES VS_DEBUGGER_COMMAND_ARGUMENTS "\"${folder_abs}\"")
endfunction()
