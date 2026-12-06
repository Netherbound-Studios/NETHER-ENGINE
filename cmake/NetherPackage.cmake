# nether_package(<game target> [EXCLUDE <suffix>...])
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
# unless NETHER_CODESIGN_IDENTITY names a Developer ID) next to the notices, and
# the zip is made with ditto (keeps the signature intact). See nether_macos_bundle.cmake.
#
# Build it from a Release (or RelWithDebInfo/MinSizeRel) configuration:
#   cmake --build --preset vs-release --target package_<game>
# Packaging a Debug build is refused (console window, slow, debug runtime).
#
# Players can drop mods into a "mods" folder next to the exe: each subfolder or
# .pak there overrides files from data.pak (see nether/core/fs.h).

# CMAKE_SOURCE_DIR: the top-level project, i.e. the game's repo when the engine is a dependency.
set(NETHER_PACKAGE_DIR ${CMAKE_SOURCE_DIR}/dist CACHE PATH "Where nether_package() writes dist folders")
# The platform part of download names: windows-x64, macos (universal), linux-x64, linux-arm64.
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _nether_cpu)
if(_nether_cpu MATCHES "^(aarch64|arm64)$")
    set(_nether_arch arm64)
else()
    set(_nether_arch x64)
endif()
if(WIN32)
    set(NETHER_PLATFORM_NAME windows-${_nether_arch} CACHE INTERNAL "")
elseif(APPLE)
    set(NETHER_PLATFORM_NAME macos CACHE INTERNAL "")
else()
    set(NETHER_PLATFORM_NAME linux-${_nether_arch} CACHE INTERNAL "")
endif()

set(_nether_check_config ${CMAKE_CURRENT_LIST_DIR}/nether_package_check.cmake CACHE INTERNAL "")
set(_nether_macos_bundle ${CMAKE_CURRENT_LIST_DIR}/nether_macos_bundle.cmake CACHE INTERNAL "")
set(_nether_plist_in ${CMAKE_CURRENT_LIST_DIR}/nether_Info.plist.in CACHE INTERNAL "")
set(NETHER_CODESIGN_IDENTITY "-" CACHE STRING
    "macOS: codesign identity for packaged apps (\"-\" = ad-hoc; e.g. \"Developer ID Application: Studio (TEAMID)\")")

function(nether_package target)
    cmake_parse_arguments(ARG "" "" "EXCLUDE" ${ARGN})
    get_target_property(product ${target} NETHER_PRODUCT)
    get_target_property(version ${target} NETHER_VERSION)
    get_target_property(assets  ${target} NETHER_ASSETS_DIR)
    if(NOT assets)
        message(FATAL_ERROR "nether_package(${target}): the game needs ASSETS (or FOLDER for Lua games)")
    endif()
    if(NOT NETHER_PAK_EXE)
        message(FATAL_ERROR "nether_package(${target}): nether_pak not available (set NETHER_PAK with a prebuilt NETHER_SHADERC)")
    endif()

    string(REPLACE " " "" file_name "${product}")
    set(platform ${NETHER_PLATFORM_NAME})
    set(dist_name ${file_name}-${version}-${platform})
    set(dist_dir  ${NETHER_PACKAGE_DIR}/${dist_name})

    set(excludes "")
    foreach(e ${ARG_EXCLUDE})
        list(APPEND excludes --exclude ${e})
    endforeach()

    if(APPLE)
        get_target_property(bundle_id ${target} NETHER_BUNDLE_ID)
        get_target_property(copyright ${target} NETHER_COPYRIGHT)
        get_target_property(icon      ${target} NETHER_ICON)
        set(work ${CMAKE_CURRENT_BINARY_DIR}/package_${target})
        add_custom_target(package_${target}
            COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nether_check_config}
            COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip ${work}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir} ${work}
            COMMAND ${NETHER_PAK_EXE} ${assets} ${work}/data.pak --compile-luau ${excludes}
            COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:${target}> -DPAK=${work}/data.pak
                    -DAPP_DIR=${dist_dir}/${product}.app -DNAME=${file_name} -DPRODUCT=${product}
                    -DVERSION=${version} -DBUNDLE_ID=${bundle_id} -DCOPYRIGHT=${copyright} -DICON=${icon}
                    -DMIN_MACOS=${CMAKE_OSX_DEPLOYMENT_TARGET} -DSIGN_IDENTITY=${NETHER_CODESIGN_IDENTITY}
                    -DWORK_DIR=${work} -DPLIST_IN=${_nether_plist_in} -P ${_nether_macos_bundle}
            COMMAND ${CMAKE_COMMAND} -E copy ${NETHER_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
            COMMAND ditto -c -k --keepParent ${dist_dir} ${dist_dir}.zip
            COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
            DEPENDS ${target} ${NETHER_SHADERC_TARGET}
            COMMENT "Packaging ${product} ${version} (.app)"
            VERBATIM)
        return()
    endif()

    add_custom_target(package_${target}
        COMMAND ${CMAKE_COMMAND} -DCONFIG=$<CONFIG> -P ${_nether_check_config}
        COMMAND ${CMAKE_COMMAND} -E rm -rf ${dist_dir} ${dist_dir}.zip
        COMMAND ${CMAKE_COMMAND} -E make_directory ${dist_dir}
        COMMAND ${CMAKE_COMMAND} -E copy $<TARGET_FILE:${target}> ${dist_dir}/${file_name}${CMAKE_EXECUTABLE_SUFFIX}
        COMMAND ${NETHER_PAK_EXE} ${assets} ${dist_dir}/data.pak --compile-luau ${excludes}
        COMMAND ${CMAKE_COMMAND} -E copy ${NETHER_THIRD_PARTY_NOTICES} ${dist_dir}/THIRD_PARTY_NOTICES.txt
        COMMAND ${CMAKE_COMMAND} -E chdir ${NETHER_PACKAGE_DIR} ${CMAKE_COMMAND} -E tar cf ${dist_name}.zip --format=zip ${dist_name}
        COMMAND ${CMAKE_COMMAND} -E echo "Packaged ${dist_dir} (+ .zip)"
        DEPENDS ${target} ${NETHER_SHADERC_TARGET}
        COMMENT "Packaging ${product} ${version}"
        VERBATIM)
endfunction()
