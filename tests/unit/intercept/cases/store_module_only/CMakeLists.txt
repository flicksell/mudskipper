cmake_minimum_required(VERSION 3.28)
project(store_module_only LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
# The store's Gamma has a config file that stops with an error; Gamma is Module-only.
find_package(Gamma CONFIG REQUIRED)
message(STATUS "R Gamma_INCLUDE_DIR=${Gamma_INCLUDE_DIR}")
# Zeta's config needs ZETA_FLAVOUR, a find-variable of its entry, which wins over the project's
# own value (a project sets Boost_USE_STATIC_LIBS OFF, and the store's Boost is static).
set(ZETA_FLAVOUR machine)
find_package(Zeta REQUIRED)
message(STATUS "R Zeta_FOUND=${Zeta_FOUND}")
# Config-mode keywords for a Module-only name: dropped with their values, not passed with MODULE.
find_package(Gamma CONFIG NO_DEFAULT_PATH NAMES Gamma CONFIGS GammaConfig.cmake
  PATH_SUFFIXES x HINTS /h PATHS /p REQUIRED)
message(STATUS "R Gamma again=${Gamma_FOUND}")
