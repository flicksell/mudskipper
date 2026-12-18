cmake_minimum_required(VERSION 3.20)
project(basic-fail-build VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

add_library(basic-fail-build src/fail.cpp)
install(
  TARGETS basic-fail-build
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
