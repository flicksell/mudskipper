# Escape hatch: plain CMake against the targets mud defined.
if(NOT MUD_AS_DEPENDENCY)
  target_compile_definitions(bin_game PRIVATE GAME_FROM_BUILD_CMAKE=1)
endif()
