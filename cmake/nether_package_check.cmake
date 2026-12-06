# Run by package_<game> targets: refuse to package a Debug build.
if(CONFIG STREQUAL "Debug")
    message(FATAL_ERROR "Refusing to package a Debug build. Use a release config, e.g.\n"
                        "  cmake --build --preset vs-release --target package_<game>")
endif()
