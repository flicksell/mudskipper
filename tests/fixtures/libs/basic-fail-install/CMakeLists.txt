cmake_minimum_required(VERSION 3.20)
project(basic-fail-install VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

add_library(basic-fail-install src/ok.cpp)
install(
  TARGETS basic-fail-install
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(CODE "message(FATAL_ERROR \"BASIC_INSTALL_FAIL_MARKER\")")
