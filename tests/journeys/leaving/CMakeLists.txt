cmake_minimum_required(VERSION 3.20)
project(almanac VERSION 1.3 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(ALMANAC_METRIC "Kilometres, not miles" ON)
option(ALMANAC_BUILD_TESTS "Build the tests" ON)

find_package(ZLIB REQUIRED)
configure_file(version.h.in version.h)

add_custom_command(
  OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/planets.inc
  COMMAND ${CMAKE_COMMAND} -DFROM=${CMAKE_CURRENT_SOURCE_DIR}/data/planets.txt
          -DTO=${CMAKE_CURRENT_BINARY_DIR}/planets.inc -P ${CMAKE_CURRENT_SOURCE_DIR}/data/embed.cmake
  DEPENDS data/planets.txt data/embed.cmake)

add_subdirectory(lib)

add_executable(almanac app/main.cpp ${CMAKE_CURRENT_BINARY_DIR}/planets.inc)
target_include_directories(almanac PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(almanac PRIVATE sky ZLIB::ZLIB)
if(ALMANAC_METRIC)
  target_compile_definitions(almanac PRIVATE ALMANAC_METRIC)
endif()
install(TARGETS almanac)
install(FILES data/planets.txt DESTINATION share/almanac)

if(ALMANAC_BUILD_TESTS)
  enable_testing()
  add_executable(sky-test tests/sky.cpp)
  target_link_libraries(sky-test PRIVATE sky)
  add_test(NAME sky COMMAND sky-test)
endif()
