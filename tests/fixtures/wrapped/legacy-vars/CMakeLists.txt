# Uses the fixture library alpha as projects written for CMake's old Find modules do: through
# the variables those modules set (yquake2 and Craft read CURL's so), and through a target name
# an index entry gives as an alias. alpha's own config file sets none of the variables.
cmake_minimum_required(VERSION 3.20)
project(legacy_vars LANGUAGES C CXX)

find_package(alpha REQUIRED)
if(NOT alpha_VERSION_STRING STREQUAL "1.0.0")
  message(FATAL_ERROR "alpha_VERSION_STRING is '${alpha_VERSION_STRING}'")
endif()

# Only the include folder the variable names: no target is linked here.
add_library(headers_only OBJECT part.c)
target_include_directories(headers_only PRIVATE ${alpha_INCLUDE_DIR})

add_executable(legacy main.cpp $<TARGET_OBJECTS:headers_only>)
target_include_directories(legacy PRIVATE ${alpha_INCLUDE_DIRS})
target_link_libraries(legacy PRIVATE ${alpha_LIBRARIES} Legacy::Alpha)
