cmake_minimum_required(VERSION 3.28)
project(arguments_store LANGUAGES NONE)
# Answered from the store: PATHS and HINTS are dropped, the components reach the config file.
find_package(alpha 1.0 CONFIG QUIET PATHS "C:\\Users\\nobody\\sdk" "" HINTS "a;b"
  COMPONENTS "C:\\Program Files\\x" "$<CONFIG:Debug>")
message(STATUS "R alpha_FOUND=${alpha_FOUND}")
# Not a dependency: refused, whatever its arguments.
find_package(Nothing QUIET PATHS "C:\\Users\\nobody\\sdk")
message(STATUS "R Nothing_FOUND=${Nothing_FOUND}")
include(FetchContent)
FetchContent_Declare(gamma URL "C:\\Users\\nobody\\gamma.zip")
FetchContent_MakeAvailable(gamma)
message(STATUS "R not reached")
