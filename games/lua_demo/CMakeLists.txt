# Orb Runner: a game written entirely in Luau. Development: run nether.exe with
# this folder (F5 reloads scripts). Shipping: cmake --build --preset vs-release
# --target package_orb_runner
nether_add_lua_game(orb_runner
    FOLDER    ${CMAKE_CURRENT_SOURCE_DIR}
    PRODUCT   "Orb Runner"
    VERSION   1.0.0
    COMPANY   "Netherbound Studios"
    COPYRIGHT "Copyright (c) 2026 Netherbound Studios")
nether_package(orb_runner EXCLUDE CMakeLists.txt)
