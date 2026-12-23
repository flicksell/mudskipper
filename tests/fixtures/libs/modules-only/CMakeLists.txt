cmake_minimum_required(VERSION 3.20)
project(modules-only LANGUAGES NONE)
# CMake modules and nothing else, as extra-cmake-modules.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/ModulesOnlyConfig.cmake"
  "set(MODULES_ONLY_PATH \"\${CMAKE_CURRENT_LIST_DIR}/../modules\")\n")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ModulesOnlyConfig.cmake"
  DESTINATION share/ModulesOnly/cmake)
install(FILES ModulesOnlyValue.cmake DESTINATION share/ModulesOnly/modules)
