cmake_minimum_required(VERSION 3.28)
project(store_spelling LANGUAGES NONE)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
# Each name is spelled otherwise than the store's files. The debug log and the Find module's own
# path carry the file name CMake asked for, which a file system that ignores case would accept
# in any spelling.
find_package(mu CONFIG REQUIRED)
message(STATUS "R mu_CONFIG=${mu_CONFIG}")
find_package(Mu REQUIRED)
message(STATUS "R Mu_CONFIG=${Mu_CONFIG}")
find_package(kappa MODULE REQUIRED)
message(STATUS "R kappa_FOUND=${kappa_FOUND}")
message(STATUS "R kappa_MODULE=${kappa_MODULE}")
message(STATUS "R kappa_INCLUDE_DIR=${kappa_INCLUDE_DIR}")
find_package(KAPPA REQUIRED)
message(STATUS "R KAPPA_FOUND=${KAPPA_FOUND}")
