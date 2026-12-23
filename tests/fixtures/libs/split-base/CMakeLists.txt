cmake_minimum_required(VERSION 3.20)
project(split-base VERSION 1.0.0 LANGUAGES CXX)
# The base of a library split over several repositories, as Qt is: a CMake package for each
# component, one above them all, and a package of the platform's found by a module of its own.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(SplitPlatform REQUIRED)

add_library(core STATIC core.cpp)
add_library(gui STATIC gui.cpp)
target_link_libraries(gui PUBLIC core PRIVATE SplitPlatform::platform)
install(FILES include/split_base.hpp DESTINATION include)
foreach(module IN ITEMS core gui)
  target_include_directories(${module} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include> $<INSTALL_INTERFACE:include>)
  set_target_properties(${module} PROPERTIES OUTPUT_NAME split_${module})
  install(TARGETS ${module} EXPORT Split${module}Targets ARCHIVE DESTINATION lib)
  install(EXPORT Split${module}Targets NAMESPACE Split:: DESTINATION lib/cmake/Split${module})
  install(FILES cmake/Split${module}Config.cmake DESTINATION lib/cmake/Split${module})
endforeach()
install(FILES cmake/SplitConfig.cmake cmake/SplitDependencies.cmake
  cmake/FindSplitPlatform.cmake DESTINATION lib/cmake/Split)
install(FILES cmake/SplitlostConfig.cmake DESTINATION lib/cmake/Splitlost)
