cmake_minimum_required(VERSION 3.16)
project(ix_tool_python VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

find_package(Python3 REQUIRED COMPONENTS Interpreter)

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/ix_tool_python_path.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/ix_tool_python_path.hpp"
    @ONLY
)

add_library(ix-tool-python src/ix_tool_python.cpp)
add_library(IxToolPython::ix-tool-python ALIAS ix-tool-python)
target_include_directories(ix-tool-python
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

install(TARGETS ix-tool-python EXPORT IxToolPythonTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxToolPythonTargets
    FILE IxToolPythonTargets.cmake
    NAMESPACE IxToolPython::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxToolPython
)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/IxToolPythonConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxToolPythonConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/IxToolPythonConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxToolPython
)
