cmake_minimum_required(VERSION 3.28)
project(store_silent_module LANGUAGES NONE)
set(path "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(CMAKE_MODULE_PATH "${path}")
# Its own Find modules, none of which sets a <Name>_FOUND (mongo-c-driver's FindUtf8Proc.cmake).
find_package(Quill REQUIRED)
message(STATUS "R Quill=[${Quill_FOUND}] ran ${QUILL_RAN}")
if(TARGET Quill::quill AND NOT DEFINED Quill_FOUND AND CMAKE_MODULE_PATH STREQUAL path)
  message(STATUS "R Quill is as the module left it")
endif()
# One of a package mud does not know.
find_package(Plume QUIET)
message(STATUS "R Plume=[${Plume_FOUND}] ran ${PLUME_RAN}")
# One that sets it to false, and one whose target is not the store's.
find_package(Vane QUIET)
message(STATUS "R Vane=[${Vane_FOUND}]")
find_package(Barb QUIET)
message(STATUS "R Barb=[${Barb_FOUND}]")
