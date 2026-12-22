cmake_minimum_required(VERSION 3.28)
project(arguments LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# Arguments that the provider must pass on as written: a Windows path, a list, an empty string,
# a quote, a generator expression, text that looks like a variable reference, brackets, an
# encoded-looking value and a trailing backslash.
set(OwnArgs_CHANGED "before")
set(OwnArgs_GONE "before")
set(OwnArgs_LINES "one\n@OwnArgs_CHANGED@;[two\\")
set("OwnArgs odd:<name>" "before")
find_package(OwnArgs MODULE COMPONENTS "C:\\Users\\nobody\\sdk" "a;b" "" "x\"y" "$<CONFIG:Debug>"
  [[${NOT_EXPANDED}]] "]=]" "[[" "%5C%25" "trailing\\")
message(STATUS "R OwnArgs_FOUND=${OwnArgs_FOUND}")
message(STATUS "R OwnArgs_PATH=${OwnArgs_PATH}")
list(LENGTH OwnArgs_LIST length)
message(STATUS "R OwnArgs_LIST=${OwnArgs_LIST} (${length})")
if(DEFINED OwnArgs_EMPTY)
  message(STATUS "R OwnArgs_EMPTY is defined")
endif()
message(STATUS "R OwnArgs_CHANGED=${OwnArgs_CHANGED}")
if(NOT DEFINED OwnArgs_GONE)
  message(STATUS "R OwnArgs_GONE is unset")
endif()
string(REPLACE "\n" "|" lines "${OwnArgs_LINES}")
message(STATUS "R OwnArgs_LINES=${lines}")
set(odd "OwnArgs odd:<name>")
message(STATUS "R odd name=${${odd}}")
message(STATUS "R OwnArgs_CACHED=${OwnArgs_CACHED}")
# Read from the cache, as without a provider: no variable of the same name stands in front of it.
set(OwnArgs_CACHED "forced" CACHE STRING "" FORCE)
message(STATUS "R OwnArgs_CACHED after FORCE=${OwnArgs_CACHED}")
ownargs_hello()

# The library's own config file, with PATHS a macro could not have passed on.
find_package(OwnConfig CONFIG PATHS "C:\\Users\\nobody\\sdk" "a;b" "" "${CMAKE_CURRENT_SOURCE_DIR}/config")
message(STATUS "R OwnConfig_FOUND=${OwnConfig_FOUND}")
message(STATUS "R OwnConfig_VALUE=${OwnConfig_VALUE}")

# Called from a function: the function's own arguments are left as they were.
function(look_up first)
  find_package(OwnArgs MODULE QUIET COMPONENTS "D:\\x")
  message(STATUS "R in a function: ${CMAKE_CURRENT_FUNCTION} ARGC=${ARGC} ARGV0=${ARGV0} ARGN=${ARGN} first=${first}")
endfunction()
look_up(given extra)
