cmake_minimum_required(VERSION 3.20)
project(split-user VERSION 1.0.0 LANGUAGES CXX)
# Needs two components of split-base, one of which split-part provides.
find_package(Split REQUIRED COMPONENTS core part)
add_library(split_user STATIC user.cpp)
target_link_libraries(split_user PRIVATE Split::part)
target_include_directories(split_user PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include>)
install(FILES split_user.hpp DESTINATION include)
install(TARGETS split_user EXPORT split-userTargets ARCHIVE DESTINATION lib)
install(EXPORT split-userTargets FILE split-userConfig.cmake NAMESPACE split-user::
  DESTINATION lib/cmake/split-user)
