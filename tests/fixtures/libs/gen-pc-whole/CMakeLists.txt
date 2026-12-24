cmake_minimum_required(VERSION 3.16)
project(gen_pc_whole VERSION 1.0.0 LANGUAGES CXX)

# A library whose parts register themselves: nothing names what is in the archive of the parts, so
# the .pc file has the linker take all of it. No CMake package.
include(GNUInstallDirs)

add_library(gen_pc_core STATIC src/core.cpp)
add_library(gen_pc_parts STATIC src/part.cpp)
foreach(target IN ITEMS gen_pc_core gen_pc_parts)
  target_include_directories(${target} PRIVATE include)
endforeach()

configure_file(pc/gen-pc-whole.pc.in gen-pc-whole.pc @ONLY)
install(TARGETS gen_pc_core gen_pc_parts ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gen-pc-whole.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
