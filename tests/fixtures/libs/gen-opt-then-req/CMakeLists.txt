cmake_minimum_required(VERSION 3.16)
project(gen_opt_then_req VERSION 1.0.0 LANGUAGES CXX)

# Looks IxOptDep up as optional first, then as required: the first pass refuses the optional
# lookup, the second is given the package.
find_package(IxOptDep QUIET)
find_package(IxOptDep REQUIRED)

include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
