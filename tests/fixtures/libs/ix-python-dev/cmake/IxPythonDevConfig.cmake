find_package(Python3 REQUIRED COMPONENTS Development.Module)
include("${CMAKE_CURRENT_LIST_DIR}/IxPythonDevTargets.cmake")
set_property(TARGET IxPythonDev::ix-python-dev APPEND PROPERTY
    INTERFACE_INCLUDE_DIRECTORIES "${Python3_INCLUDE_DIRS}")
