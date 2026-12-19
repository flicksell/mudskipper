cmake_minimum_required(VERSION 3.16)
project(ix_components_user VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

find_package(IxComps REQUIRED COMPONENTS Extra)

add_library(ixc_user src/user.cpp)
target_include_directories(ixc_user PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(ixc_user PUBLIC IxComps::Extra)
set_target_properties(ixc_user PROPERTIES EXPORT_NAME ixc_user)

install(TARGETS ixc_user EXPORT IxCompsUserTargets)
install(EXPORT IxCompsUserTargets NAMESPACE IxCompsUser::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCompsUser)
install(FILES cmake/IxCompsUserConfig.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxCompsUser)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
