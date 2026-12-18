cmake_minimum_required(VERSION 3.28)
project(store_module_only LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
# The store's Gamma has a config file that stops with an error; Gamma is Module-only.
find_package(Gamma CONFIG REQUIRED)
message(STATUS "R Gamma_INCLUDE_DIR=${Gamma_INCLUDE_DIR}")
# Zeta's config needs ZETA_FLAVOUR, a find-variable of its entry.
find_package(Zeta REQUIRED)
message(STATUS "R Zeta_FOUND=${Zeta_FOUND}")
