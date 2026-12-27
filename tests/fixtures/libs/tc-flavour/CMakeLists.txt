# Says what it was compiled with: the flags of the toolchain file it was built with.
cmake_minimum_required(VERSION 3.20)
project(tc-flavour VERSION 1.0.0 LANGUAGES CXX)

# What a toolchain file says of the project's own packages is not for a library.
if("${CMAKE_PREFIX_PATH}" MATCHES "/of-the-project" OR CMAKE_STAGING_PREFIX)
  message(FATAL_ERROR "the project's folders reached this build: ${CMAKE_PREFIX_PATH}")
endif()

add_library(tc-flavour src/flavour.cpp)
target_include_directories(tc-flavour PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)
install(TARGETS tc-flavour EXPORT tc-flavour ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
install(EXPORT tc-flavour NAMESPACE tc-flavour:: FILE tc-flavour-config.cmake
  DESTINATION lib/cmake/tc-flavour)
