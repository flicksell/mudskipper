# cmake -DCSV=<file> -DOUT=<file> -P planets.cmake
file(STRINGS "${CSV}" lines)
list(POP_FRONT lines)  # the names of the columns
set(rows "")
foreach(line IN LISTS lines)
  string(REPLACE "," ";" fields "${line}")
  list(GET fields 0 name)
  list(GET fields 1 radius)
  list(GET fields 2 moons)
  string(APPEND rows "    {\"${name}\", ${radius}, ${moons}},\n")
endforeach()
file(WRITE "${OUT}" "// Generated from planets.csv: edit that file instead.
#include \"planets.hpp\"

static constexpr Planet kPlanets[] = {
${rows}};

const std::span<const Planet> planets = kPlanets;
")
