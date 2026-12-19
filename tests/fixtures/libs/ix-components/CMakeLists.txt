cmake_minimum_required(VERSION 3.16)
project(ix_components VERSION 1.0.0 LANGUAGES CXX)

# A package that, like SFML, defines no target unless it is asked for components. Each component
# has its own export file, IxComps<Component>Targets.cmake, unless IXC_ONE_FILE puts both in one
# file whose name says nothing about them.
option(IXC_ONE_FILE "Export both components in one IxCompsTargets.cmake" OFF)

include(GNUInstallDirs)

add_library(ixc_core src/core.cpp)
add_library(ixc_extra src/extra.cpp)
target_link_libraries(ixc_extra PUBLIC ixc_core)
foreach(target IN ITEMS ixc_core ixc_extra)
  target_include_directories(${target} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
endforeach()
set_target_properties(ixc_core PROPERTIES EXPORT_NAME Core)
set_target_properties(ixc_extra PROPERTIES EXPORT_NAME Extra)

set(dir ${CMAKE_INSTALL_LIBDIR}/cmake/IxComps)
if(IXC_ONE_FILE)
  install(TARGETS ixc_core ixc_extra EXPORT IxCompsTargets)
  install(EXPORT IxCompsTargets NAMESPACE IxComps:: DESTINATION ${dir})
  set(config cmake/IxCompsOneFileConfig.cmake)
else()
  install(TARGETS ixc_core EXPORT IxCompsCoreTargets)
  install(TARGETS ixc_extra EXPORT IxCompsExtraTargets)
  install(EXPORT IxCompsCoreTargets NAMESPACE IxComps:: DESTINATION ${dir})
  install(EXPORT IxCompsExtraTargets NAMESPACE IxComps:: DESTINATION ${dir})
  set(config cmake/IxCompsConfig.cmake)
endif()
install(FILES ${config} DESTINATION ${dir} RENAME IxCompsConfig.cmake)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
