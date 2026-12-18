cmake_minimum_required(VERSION 3.28)
project(store_module LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# A decoy with the same header comes first in CMAKE_PREFIX_PATH; Beta_ROOT is searched before it.
list(PREPEND CMAKE_PREFIX_PATH "${DECOY}")
find_package(Beta REQUIRED)
message(STATUS "R Beta_INCLUDE_DIR=${Beta_INCLUDE_DIR}")
