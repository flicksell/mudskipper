cmake_minimum_required(VERSION 3.16)
project(ix_tool_git VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

option(IX_WRONG_CASE "Look up lowercase 'git' instead of allowlisted 'Git'" OFF)

if(IX_WRONG_CASE)
    find_package(git REQUIRED)
else()
    find_package(Git REQUIRED)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ix_tool_git_path.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/ix_tool_git_path.hpp"
    @ONLY
)

add_library(ix-tool-git src/ix_tool_git.cpp)
add_library(IxToolGit::ix-tool-git ALIAS ix-tool-git)
target_include_directories(ix-tool-git
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

install(TARGETS ix-tool-git EXPORT IxToolGitTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxToolGitTargets
    FILE IxToolGitTargets.cmake
    NAMESPACE IxToolGit::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxToolGit
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxToolGitConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxToolGitConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxToolGitConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxToolGit
)
