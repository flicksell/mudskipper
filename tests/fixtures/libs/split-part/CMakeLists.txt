cmake_minimum_required(VERSION 3.20)
project(split-part VERSION 1.0.0 LANGUAGES CXX)
# A component of split-base in a repository of its own, as qtsvg and qt5compat are. Its config
# file looks a package up with a module it installs into the base's folder.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(Split REQUIRED COMPONENTS gui)
find_package(SplitExtras REQUIRED)
add_library(part STATIC part.cpp)
target_link_libraries(part PUBLIC Split::gui SplitExtras::extras)
target_include_directories(part PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}> $<INSTALL_INTERFACE:include>)
set_target_properties(part PROPERTIES OUTPUT_NAME split_part)
install(FILES split_part.hpp DESTINATION include)
install(TARGETS part EXPORT SplitpartTargets ARCHIVE DESTINATION lib)
install(EXPORT SplitpartTargets NAMESPACE Split:: DESTINATION lib/cmake/Splitpart)
install(FILES cmake/SplitpartConfig.cmake DESTINATION lib/cmake/Splitpart)
install(FILES cmake/FindSplitExtras.cmake DESTINATION lib/cmake/Split)
