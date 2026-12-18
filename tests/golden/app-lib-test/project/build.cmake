# Escape hatch: plain CMake against the targets cx defined.
target_compile_definitions(bin_game PRIVATE GAME_FROM_BUILD_CMAKE=1)
