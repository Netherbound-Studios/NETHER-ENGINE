# nova_package(<game target> [EXCLUDE <suffix>...])
#
# Adds a `package_<game>` target that builds a distributable folder and zip:
#
#   dist/<Product>-<version>-windows-x64/
#       <Product>.exe              statically linked (SDL, MSVC runtime), icon + version info
#       data.pak                   the game's ASSETS folder; Luau scripts precompiled
#       THIRD_PARTY_NOTICES.txt    licenses of everything linked in
#   dist/<Product>-<version>-windows-x64.zip
#
# On macOS the folder holds <Product>.app (exe in Contents/MacOS, data.pak in
# Contents/Resources, Info.plist, icon.icns from ICON, code signature: ad-hoc
# unless NOVA_CODESIGN_IDENTITY names a Developer ID) next to the notices, and
# the zip is made with ditto (keeps the signature intact). See nova_macos_bundle.cmake.
#
# Build it from a Release (or RelWithDebInfo/MinSizeRel) configuration:
#   cmake --build --preset vs-release --target package_<game>
# Packaging a Debug build is refused (console window, slow, debug runtime).
#
# Players can drop mods into a "mods" folder next to the exe: each subfolder or
# .pak there overrides files from data.pak (see nova/core/fs.h).

# CMAKE_SOURCE_DIR: the top-level project, i.e. the game's repo when the engine is a dependency.
set(NOVA_PACKAGE_DIR ${CMAKE_SOURCE_DIR}/dist CACHE PATH "Where nova_package() writes dist folders")
set(_nova_check_config ${CMAKE_CURRENT_LIST_DIR}/nova_package_check.cmake CACHE INTERNAL "")
set(_nova_macos_bundle ${CMAKE_CURRENT_LIST_DIR}/nova_macos_bundle.cmake CACHE INTERNAL "")
set(_nova_plist_in ${CMAKE_CURRENT_LIST_DIR}/nova_Info.plist.in CACHE INTERNAL "")
set(NOVA_CODESIGN_IDENTITY "-" CACHE STRING
    "macOS: codesign identity for packaged apps (\"-\" = ad-hoc; e.g. \"Developer ID Application: Studio (TEAMID)\")")

function(nova_package target)
    cmake_parse_arguments(ARG "" "" "EXCLUDE" ${ARGN})
    get_target_property(product ${target} NOVA_PRODUCT)
    get_target_property(version ${target} NOVA_VERSION)
    get_target_property(assets  ${target} NOVA_ASSETS_DIR)
    if(NOT assets)
        message(FATAL_ERROR "nova_package(${target}): the game needs ASSETS (or FOLDER for Lua games)")
    endif()
    if(NOT NOVA_PAK_EXE)
        message(FATAL_ERROR "nova_package(${target}): nova_pak not available (set NOVA_PAK with a prebuilt NOVA_SHADERC)")
    endif()

    string(REPLACE " " "" file_name "${product}")
    if(WIN32)
        set(platform windows-x64)
    elseif(APPLE)
        set(platform macos)
    else()
        set(platform linux-x64)
    endif()
    set(dist_name ${file_name}-${version}-${platform})
    set(dist_dir  ${NOVA_PACKAGE_DIR}/${dist_name})

    set(excludes "")
    foreach(e ${ARG_EXCLUDE})
        list(APPEND excludes --exclude ${e})
    endforeach()

    if(APPLE)
        get_target_property(bundle_id ${target} NOVA_BUNDLE_ID)
        get_target_property(copyright ${target} NOVA_COPYRIGHT)
        get_target_property(icon      ${target} NOVA_ICON)
        set(work ${CMAKE_CURRENT_BINARY_DIR}/package_${target})
        add_custom_target(package_${target}
            COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nova_check_config}
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip ${work}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir} ${work}
            COMMAND ${NOVA_PAK_EXE} ${assets} ${work}/data.pak --compile-luau ${excludes}
            COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:${target}> -DPAK=${work}/data.pak
                    -DAPP_DIR=${dist_dir}/${product}.app -DNAME=${file_name} -DPRODUCT=${product}
                    -DVERSION=${version} -DBUNDLE_ID=${bundle_id} -DCOPYRIGHT=${copyright} -DICON=${icon}
                    -DMIN_MACOS=${CMAKE_OSX_DEPLOYMENT_TARGET} -DSIGN_IDENTITY=${NOVA_CODESIGN_IDENTITY}
                    -DWORK_DIR=${work} -DPLIST_IN=${_nova_plist_in} -P ${_nova_macos_bundle}
            COMMAND ${CMAKE_COMMAND} -E copy ${NOVA_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
            COMMAND ditto -c -k --keepParent ${dist_dir} ${dist_dir}.zip
            COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
            DEPENDS ${target} ${NOVA_SHADERC_TARGET}
            COMMENT "Packaging ${product} ${version} (.app)"
            VERBATIM)
        return()
    endif()

    add_custom_target(package_${target}
        COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nova_check_config}
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip
        COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir}
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${target}> ${dist_dir}/${file_name}${CMAKE_EXECUTABLE_SUFFIX}
        COMMAND ${NOVA_PAK_EXE} ${assets} ${dist_dir}/data.pak --compile-luau ${excludes}
        COMMAND ${CMAKE_COMMAND} -E copy ${NOVA_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
        COMMAND ${CMAKE_COMMAND} -E chdir ${NOVA_PACKAGE_DIR} ${CMAKE_COMMAND} -E tar cf ${dist_name}.zip --format=zip ${dist_name}
        COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
        DEPENDS ${target} ${NOVA_SHADERC_TARGET}
        COMMENT "Packaging ${product} ${version}"
        VERBATIM)
endfunction()
