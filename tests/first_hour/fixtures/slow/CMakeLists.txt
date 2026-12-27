cmake_minimum_required(VERSION 3.20)
project(slow CXX)

# One step that takes a minute, and one that compiles for long; SLOW says which `all` has. Each
# makes <name>.started when it starts.
set(sleeps_all "")
set(compiles_all "")
set($ENV{SLOW}_all ALL)

add_custom_target(sleeps ${sleeps_all}
  COMMAND ${CMAKE_COMMAND} -E touch sleeps.started
  COMMAND ${CMAKE_COMMAND} -E sleep 60)

add_custom_target(compiling COMMAND ${CMAKE_COMMAND} -E touch compiles.started)
add_library(long OBJECT EXCLUDE_FROM_ALL long.cpp)
add_dependencies(long compiling)
add_custom_target(compiles ${compiles_all})
add_dependencies(compiles long)
