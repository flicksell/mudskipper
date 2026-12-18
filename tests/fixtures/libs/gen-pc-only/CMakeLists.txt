cmake_minimum_required(VERSION 3.16)
project(gen_pc_only VERSION 1.0.0 LANGUAGES CXX)

# Two static libraries, `b` needing `a`, described by .pc files only: no CMake package.
include(GNUInstallDirs)

add_library(gen_pc_a STATIC src/gen_pc_a.cpp)
add_library(gen_pc_b STATIC src/gen_pc_b.cpp)
target_include_directories(gen_pc_a PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(gen_pc_b PRIVATE gen_pc_a)

configure_file(pc/gen-pc-a.pc.in gen-pc-a.pc @ONLY)
configure_file(pc/gen-pc-b.pc.in gen-pc-b.pc @ONLY)

install(TARGETS gen_pc_a gen_pc_b ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gen-pc-a.pc" "${CMAKE_CURRENT_BINARY_DIR}/gen-pc-b.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
