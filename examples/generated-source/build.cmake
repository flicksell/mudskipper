# mud includes this at the end of the CMakeLists.txt it generates, when the targets exist.
set(csv "${MUD_PROJECT_DIR}/data/planets.csv")
set(script "${MUD_PROJECT_DIR}/cmake/planets.cmake")
set(generated "${CMAKE_BINARY_DIR}/generated/planets.cpp")

# Runs during the build, and again only when the data or the script changed.
add_custom_command(
  OUTPUT "${generated}"
  COMMAND "${CMAKE_COMMAND}" "-DCSV=${csv}" "-DOUT=${generated}" -P "${script}"
  DEPENDS "${csv}" "${script}"
  COMMENT "Generating planets.cpp from planets.csv"
  VERBATIM
)
target_sources(bin_generated-source PRIVATE "${generated}")

# A setting of the project, given in mud.toml under [cmake] options.
set(LARGE_PLANET_KM 50000 CACHE STRING "From which radius on a planet is called large")
target_compile_definitions(bin_generated-source PRIVATE "LARGE_PLANET_KM=${LARGE_PLANET_KM}")
