cmake_minimum_required(VERSION 3.28)
project(library_module_confined LANGUAGES NONE)
# A folder outside the tree first: its FindOwnMod.cmake must not be the one that runs.
list(APPEND CMAKE_MODULE_PATH "${DECOY}/cmake" "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
list(APPEND CMAKE_PREFIX_PATH "${DECOY}")
find_package(OwnMod REQUIRED)
message(STATUS "R OwnMod_WHERE=${OwnMod_WHERE}")
message(STATUS "R CMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}")
# The store's Alpha looks up LibOnly, which only the library's own Find module answers: that
# search stays confined to the store.
find_package(Alpha REQUIRED)
message(STATUS "R LibOnly_FOUND=${LibOnly_FOUND}")
message(STATUS "R LibOnly_INCLUDE_DIR=${LibOnly_INCLUDE_DIR}")
