cmake_minimum_required(VERSION 3.28)
project(store_find_module LANGUAGES NONE)
# Web's config file adds its own folder to CMAKE_MODULE_PATH and looks Helper up there.
find_package(Web REQUIRED)
message(STATUS "R Web_FOUND=${Web_FOUND}")
message(STATUS "R Helper_INCLUDE_DIR=${Helper_INCLUDE_DIR}")
# Web's module folder is still on the path, but Web is no longer being loaded.
unset(Helper_FOUND)
find_package(Helper QUIET)
message(STATUS "R Helper_FOUND=${Helper_FOUND}")
