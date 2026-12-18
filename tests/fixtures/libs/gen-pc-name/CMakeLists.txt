cmake_minimum_required(VERSION 3.16)
project(gen_pc_name VERSION 1.0.0 LANGUAGES CXX)

# A header and a .pc file, installed twice: once under a name that would put a command into a
# package written from it.
include(GNUInstallDirs)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
configure_file(pc/gen-pc-name.pc.in gen-pc-name.pc @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gen-pc-name.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/gen-pc-name.pc"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig
        RENAME "x)\nmessage(FATAL_ERROR injected)\n#.pc")
