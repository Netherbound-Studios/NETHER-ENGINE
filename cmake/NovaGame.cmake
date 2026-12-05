# nova_add_game(<name> SOURCES <files...> [ASSETS <dir>]
#               [PRODUCT <display name>] [VERSION <x.y.z>] [COMPANY <text>]
#               [COPYRIGHT <text>] [ICON <file.ico>] [BUNDLE_ID <com.studio.game>])
#
# Creates a game executable linked against the engine. The engine owns the
# program entry point (SDL main callbacks); the game only implements nova_main().
# ASSETS: a folder copied next to the executable as "assets/" after each build,
# which is where nova::fs::read_asset looks by default in development. Packaged
# builds read the same files from data.pak instead (see NovaPackage.cmake).
# PRODUCT/VERSION/COMPANY/COPYRIGHT/ICON go into the Windows exe resources
# (Explorer icon, Properties > Details) and name the packaged build. On macOS
# they fill the packaged .app's Info.plist; ICON (.ico, .png or .icns) becomes its
# icon.icns. BUNDLE_ID: the app's CFBundleIdentifier (default com.<company>.<name>).
#
# nova_add_lua_game(<name> FOLDER <dir> [EXTENSIONS <ext>...] [PRODUCT ...] [VERSION ...] ...)
#
# A pure-Lua game: the generic runtime (runtime/main.cpp) built as its own
# executable with the game's name, icon and version, running FOLDER
# (main.luau, conf.luau and assets). EXTENSIONS: native extensions (made with
# nova_add_extension) compiled into the exe; scripts see them as nova.ext.<name>.
#
# nova_add_extension(<name> SOURCES <files...> [PLATFORMS <system>...])
#
# Native code for Lua games (platform SDKs, custom systems): see
# nova/lua/extension.h. One of the sources defines the entry point with
# NOVA_EXTENSION(<name>). PLATFORMS: the CMAKE_SYSTEM_NAMEs it builds for (e.g.
# Windows Linux Darwin); elsewhere, games that list it build without it and
# scripts see nova.ext.<name> == nil. Omitted = every platform.

# Cache (INTERNAL) so the functions below also work when called from a project
# that pulls the engine in with add_subdirectory / FetchContent: functions run in
# the caller's scope, where the engine's normal variables are not visible.
set(NOVA_ENTRY_SOURCE   ${CMAKE_CURRENT_LIST_DIR}/../engine/src/entry/main.cpp CACHE INTERNAL "")
set(NOVA_RUNTIME_SOURCE ${CMAKE_CURRENT_LIST_DIR}/../runtime/main.cpp CACHE INTERNAL "")
set(NOVA_DEFAULT_ICON   ${CMAKE_CURRENT_LIST_DIR}/../engine/resources/nova.ico CACHE INTERNAL "")
set(NOVA_RC_TEMPLATE    ${CMAKE_CURRENT_LIST_DIR}/nova_game.rc.in CACHE INTERNAL "")

function(nova_add_game name)
    cmake_parse_arguments(ARG "" "ASSETS;PRODUCT;VERSION;COMPANY;COPYRIGHT;ICON;BUNDLE_ID" "SOURCES" ${ARGN})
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
        NOVA_COPYRIGHT "${ARG_COPYRIGHT}"
    )
    if(ARG_ICON)
        get_filename_component(icon_abs ${ARG_ICON} ABSOLUTE)
    else()
        get_filename_component(icon_abs ${NOVA_DEFAULT_ICON} ABSOLUTE)
    endif()
    set_target_properties(${name} PROPERTIES NOVA_ICON ${icon_abs})
    if(NOT ARG_BUNDLE_ID)  # com.<company>.<name>: lowercase, a-z 0-9 - only
        set(ARG_BUNDLE_ID "")
        foreach(part "${ARG_COMPANY}" "${name}")
            if(part STREQUAL "")
                set(part nova)
            endif()
            string(TOLOWER "${part}" part)
            string(REGEX REPLACE "[^a-z0-9]" "-" part "${part}")
            string(APPEND ARG_BUNDLE_ID ".${part}")
        endforeach()
        set(ARG_BUNDLE_ID "com${ARG_BUNDLE_ID}")
    endif()
    set_target_properties(${name} PROPERTIES NOVA_BUNDLE_ID "${ARG_BUNDLE_ID}")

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

function(nova_add_extension name)
    cmake_parse_arguments(ARG "" "" "SOURCES;PLATFORMS" ${ARGN})
    if(NOT name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
        message(FATAL_ERROR "nova_add_extension(${name}): the name must be a C identifier (it becomes nova.ext.${name})")
    endif()
    if(NOT ARG_SOURCES)
        message(FATAL_ERROR "nova_add_extension(${name}): SOURCES is required")
    endif()
    if(ARG_PLATFORMS AND NOT CMAKE_SYSTEM_NAME IN_LIST ARG_PLATFORMS)
        message(STATUS "NOVA: extension '${name}' is not built for ${CMAKE_SYSTEM_NAME} (only ${ARG_PLATFORMS})")
        set_property(GLOBAL PROPERTY NOVA_EXT_SKIPPED_${name} TRUE)
        return()
    endif()
    add_library(nova_ext_${name} STATIC ${ARG_SOURCES})
    target_link_libraries(nova_ext_${name} PUBLIC nova::lua PRIVATE nova::options)
    if(NOVA_STATIC_CRT)
        set_target_properties(nova_ext_${name} PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    endif()
endfunction()

# Links the listed extensions into a Lua game and generates the code that
# registers them (an empty list is fine: the runtime always calls it).
function(nova_link_extensions target)
    set(decls "")
    set(calls "")
    foreach(ext ${ARGN})
        get_property(skipped GLOBAL PROPERTY NOVA_EXT_SKIPPED_${ext})
        if(skipped)
            continue()
        endif()
        if(NOT TARGET nova_ext_${ext})
            message(FATAL_ERROR "${target}: unknown extension '${ext}' (define it with nova_add_extension before the game)")
        endif()
        target_link_libraries(${target} PRIVATE nova_ext_${ext})
        string(APPEND decls "nova::lua::Extension nova_extension_${ext}();\n")
        string(APPEND calls "    nova::lua::register_extension(nova_extension_${ext}());\n")
    endforeach()
    set(file ${CMAKE_CURRENT_BINARY_DIR}/${target}_extensions.cpp)
    file(CONFIGURE OUTPUT ${file} CONTENT
"// Generated by nova_link_extensions(): registers ${target}'s native extensions.
#include \"nova/lua/extension.h\"

${decls}
void nova_register_extensions() {
${calls}}
")
    target_sources(${target} PRIVATE ${file})
endfunction()

function(nova_add_lua_game name)
    # nova_add_game's keywords are listed too, so EXTENSIONS (a list) stops at them.
    set(game_keys PRODUCT VERSION COMPANY COPYRIGHT ICON BUNDLE_ID)
    cmake_parse_arguments(ARG "" "FOLDER;${game_keys}" "EXTENSIONS" ${ARGN})
    if(NOT ARG_FOLDER)
        message(FATAL_ERROR "nova_add_lua_game(${name}): FOLDER is required")
    endif()
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "nova_add_lua_game(${name}): unexpected arguments: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    set(game_args "")
    foreach(key ${game_keys})
        if(DEFINED ARG_${key})
            list(APPEND game_args ${key} "${ARG_${key}}")
        endif()
    endforeach()
    nova_add_game(${name} SOURCES ${NOVA_RUNTIME_SOURCE} ASSETS ${ARG_FOLDER} ${game_args})
    target_link_libraries(${name} PRIVATE nova::lua)
    nova_link_extensions(${name} ${ARG_EXTENSIONS})
    # Debugging from Visual Studio runs the source folder itself (not the copy next
    # to the exe): edits show up on F5-reload, and dev tools (nova.dev) can write there.
    get_filename_component(folder_abs ${ARG_FOLDER} ABSOLUTE)
    set_target_properties(${name} PROPERTIES VS_DEBUGGER_COMMAND_ARGUMENTS "\"${folder_abs}\"")
endfunction()
