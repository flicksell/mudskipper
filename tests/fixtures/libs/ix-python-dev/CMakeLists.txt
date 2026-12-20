cmake_minimum_required(VERSION 3.16)
project(ix_python_dev VERSION 1.0.0 LANGUAGES C)

include(GNUInstallDirs)

# As pybind11: the library builds without Python, and its installed package looks up Python's
# development files for whatever links it.
add_library(ix-python-dev src/ix_python_dev.c)
target_include_directories(ix-python-dev PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

install(TARGETS ix-python-dev EXPORT IxPythonDevTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT IxPythonDevTargets
    FILE IxPythonDevTargets.cmake
    NAMESPACE IxPythonDev::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPythonDev
)
install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/IxPythonDevConfig.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/IxPythonDev
)
