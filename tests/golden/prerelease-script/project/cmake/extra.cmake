# Escape hatch: checks the variables mud provides and passes them to the code.
list(LENGTH MUD_TARGETS target_count)
foreach(target IN LISTS MUD_TARGETS)
  target_compile_definitions(${target} PRIVATE
    "BETA_FULL_VERSION=\"${MUD_PACKAGE_VERSION}\""
    "BETA_PROJECT_VERSION=\"${PROJECT_VERSION}\""
    "BETA_LIB=\"${MUD_LIB}\""
    "BETA_TARGET_COUNT=${target_count}")
endforeach()
