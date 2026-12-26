cmake_minimum_required(VERSION 3.15)
project(libtermkey VERSION 0.22 LANGUAGES C)

find_package(unibilium REQUIRED) # the terminal database

add_library(termkey STATIC termkey.c driver-csi.c driver-ti.c)
set_target_properties(termkey PROPERTIES C_STANDARD 99)
target_compile_definitions(termkey PRIVATE HAVE_UNIBILIUM)
target_include_directories(termkey PUBLIC $<INSTALL_INTERFACE:include>)
target_link_libraries(termkey PRIVATE unibilium::unibilium)

file(CONFIGURE OUTPUT termkey.pc @ONLY CONTENT [[
prefix=${pcfiledir}/../..
libdir=${prefix}/lib
includedir=${prefix}/include

Name: termkey
Description: Abstract terminal key input library
Version: @PROJECT_VERSION@
Requires.private: unibilium
Libs: -L${libdir} -ltermkey
Cflags: -I${includedir}
]])
file(CONFIGURE OUTPUT termkey-config.cmake @ONLY CONTENT [[
include(CMakeFindDependencyMacro)
find_dependency(unibilium)
include("${CMAKE_CURRENT_LIST_DIR}/termkey-targets.cmake")
]])
install(FILES termkey.h DESTINATION include)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/termkey.pc DESTINATION lib/pkgconfig)
install(TARGETS termkey EXPORT termkey-targets DESTINATION lib)
install(EXPORT termkey-targets NAMESPACE libtermkey:: DESTINATION lib/cmake/termkey)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/termkey-config.cmake DESTINATION lib/cmake/termkey)
