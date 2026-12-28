# `embed` is a program of this project: it is built first, and then run to write motto.cpp.
add_custom_command(
  OUTPUT motto.cpp
  COMMAND bin_embed "${MUD_PROJECT_DIR}/data/motto.txt" motto.cpp
  DEPENDS bin_embed "${MUD_PROJECT_DIR}/data/motto.txt"
  VERBATIM
)
target_sources(bin_motto PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/motto.cpp")
