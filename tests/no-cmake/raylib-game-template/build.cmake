add_custom_command(TARGET bin_raylib-game POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_directory "${MUD_PROJECT_DIR}/src/resources" "$<TARGET_FILE_DIR:bin_raylib-game>/resources")
