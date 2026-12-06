# Run by package_<game> on macOS (cmake -P): builds <APP_DIR> (X.app) from the
# game's exe and data.pak (into Contents/Resources: SDL_GetBasePath() in a bundle).
#
#   -DEXE= -DPAK= -DAPP_DIR= -DNAME= -DPRODUCT= -DVERSION= -DBUNDLE_ID= -DCOPYRIGHT=
#   -DICON=<.ico/.png/.icns> -DMIN_MACOS= -DSIGN_IDENTITY= -DWORK_DIR= -DPLIST_IN=
#
# The icon is converted with the system's sips + iconutil (part of macOS).
# SIGN_IDENTITY "-" = ad-hoc (runs on this Mac; other Macs warn when downloaded);
# a "Developer ID Application: ..." identity also enables the hardened runtime,
# which notarization requires.

set(contents ${APP_DIR}/Contents)
file(REMOVE_RECURSE ${APP_DIR})
file(MAKE_DIRECTORY ${contents}/MacOS ${contents}/Resources)
file(COPY_FILE ${EXE} ${contents}/MacOS/${NAME})
file(CHMOD ${contents}/MacOS/${NAME} PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
     GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
file(COPY_FILE ${PAK} ${contents}/Resources/data.pak)  # before signing: the seal covers it

# ---- icon.icns
function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${ARGV0} failed: ${err}")
    endif()
endfunction()

if(ICON MATCHES "\\.icns$")
    file(COPY_FILE ${ICON} ${contents}/Resources/icon.icns)
else()
    set(iconset ${WORK_DIR}/icon.iconset)
    file(REMOVE_RECURSE ${iconset})
    file(MAKE_DIRECTORY ${iconset})
    run(sips -s format png ${ICON} --out ${WORK_DIR}/icon_source.png)  # an .ico: its largest image
    execute_process(COMMAND sips -g pixelWidth ${WORK_DIR}/icon_source.png OUTPUT_VARIABLE out)
    string(REGEX MATCH "pixelWidth: ([0-9]+)" _ "${out}")
    set(source_size ${CMAKE_MATCH_1})
    # iconset names: icon_<points>x<points>[@2x].png; never scale up
    foreach(entry 16:16 16@2x:32 32:32 32@2x:64 128:128 128@2x:256 256:256 256@2x:512 512:512 512@2x:1024)
        string(REPLACE ":" ";" parts ${entry})
        list(GET parts 0 label)
        list(GET parts 1 pixels)
        if(pixels GREATER source_size)
            continue()
        endif()
        string(REGEX REPLACE "^([0-9]+)" "\\1x\\1" file_label ${label})
        run(sips -z ${pixels} ${pixels} ${WORK_DIR}/icon_source.png --out ${iconset}/icon_${file_label}.png)
    endforeach()
    run(iconutil -c icns ${iconset} -o ${contents}/Resources/icon.icns)
endif()

# ---- Info.plist (XML-escaped text)
foreach(var PRODUCT COPYRIGHT)
    string(REPLACE "&" "&amp;" v "${${var}}")
    string(REPLACE "<" "&lt;" v "${v}")
    string(REPLACE ">" "&gt;" v "${v}")
    set(${var}_XML "${v}")
endforeach()
configure_file(${PLIST_IN} ${contents}/Info.plist @ONLY)
run(plutil -lint ${contents}/Info.plist)

# ---- signature
set(sign_args --force --sign "${SIGN_IDENTITY}")
if(NOT SIGN_IDENTITY STREQUAL "-")
    list(APPEND sign_args --options runtime --timestamp)
endif()
run(codesign ${sign_args} ${APP_DIR})
