# As libjpeg-turbo: its static library's target is called after it, stilt::stilt-static, and mud gives
# the plain stilt::stilt too.
cmake_minimum_required(VERSION 3.20)
project(stilt VERSION 1.0.0 LANGUAGES C)
add_library(stilt-static STATIC stilt.c)
target_include_directories(stilt-static PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>"
  "$<INSTALL_INTERFACE:include>")
install(TARGETS stilt-static EXPORT stilt DESTINATION lib)
install(FILES stilt.h DESTINATION include)
install(EXPORT stilt NAMESPACE stilt:: FILE stilt-config.cmake DESTINATION lib/cmake/stilt)
