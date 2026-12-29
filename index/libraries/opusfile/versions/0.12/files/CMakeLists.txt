cmake_minimum_required(VERSION 3.15)
project(opusfile VERSION 0.12 LANGUAGES C)

find_package(Ogg REQUIRED)
find_package(Opus REQUIRED)

add_library(opusfile STATIC src/info.c src/internal.c src/opusfile.c src/stream.c)
target_include_directories(opusfile PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)
target_link_libraries(opusfile PUBLIC Ogg::ogg Opus::opus)
if(UNIX)
  target_link_libraries(opusfile PUBLIC m)
  set(LIBS_PRIVATE -lm)
endif()

file(CONFIGURE OUTPUT opusfile.pc @ONLY CONTENT [[
prefix=${pcfiledir}/../..
libdir=${prefix}/lib
includedir=${prefix}/include

Name: opusfile
Description: High-level Opus decoding library
Version: @PROJECT_VERSION@
Requires.private: ogg >= 1.3 opus >= 1.0.1
Libs: -L${libdir} -lopusfile
Libs.private: @LIBS_PRIVATE@
Cflags: -I${includedir}
]])
file(CONFIGURE OUTPUT opusfile-config.cmake @ONLY CONTENT [[
include(CMakeFindDependencyMacro)
find_dependency(Ogg)
find_dependency(Opus)
include("${CMAKE_CURRENT_LIST_DIR}/opusfile-targets.cmake")
]])
install(FILES include/opusfile.h DESTINATION include)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/opusfile.pc DESTINATION lib/pkgconfig)
install(TARGETS opusfile EXPORT opusfile-targets DESTINATION lib)
install(EXPORT opusfile-targets NAMESPACE opusfile:: DESTINATION lib/cmake/opusfile)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/opusfile-config.cmake DESTINATION lib/cmake/opusfile)
