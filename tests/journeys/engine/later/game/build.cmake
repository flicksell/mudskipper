set(packed "${CMAKE_CURRENT_BINARY_DIR}/level.cpp")
add_custom_command(OUTPUT "${packed}" COMMAND bin_packer "${MUD_PROJECT_DIR}/levels/one.txt" "${packed}"
  DEPENDS "${MUD_PROJECT_DIR}/levels/one.txt" VERBATIM)
target_sources(bin_game PRIVATE "${packed}")
