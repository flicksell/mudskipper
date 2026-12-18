cmake_minimum_required(VERSION 3.16)
project(ix_no_cmake_pkg VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

add_library(ix_no_cmake_pkg STATIC src/ix_no_cmake_pkg.cpp)
target_include_directories(ix_no_cmake_pkg PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix_no_cmake_pkg
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
