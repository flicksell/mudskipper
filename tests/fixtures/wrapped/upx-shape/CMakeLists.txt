# The shape of upx's top-level CMakeLists.txt: the minimum version chosen in an if, and Git looked
# up in an if before project(), to stamp the program with the revision.
if(DEFINED UPX_SHAPE_CMAKE_MINIMUM_REQUIRED_VERSION)
    cmake_minimum_required(VERSION "${UPX_SHAPE_CMAKE_MINIMUM_REQUIRED_VERSION}" FATAL_ERROR)
else()
    cmake_minimum_required(VERSION "3.10" FATAL_ERROR)
endif()

set(GITREV_SHORT "")
if(IS_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/.git" AND NOT UPX_SHAPE_DISABLE_GITREV)
    find_package(Git)
    if(GIT_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --short=12 HEAD
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            OUTPUT_VARIABLE GITREV_SHORT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
endif()

project(upx_shape VERSION 1.0 LANGUAGES C CXX)

add_executable(upx_shape main.cpp)
target_compile_definitions(upx_shape PRIVATE "GITREV=\"${GITREV_SHORT}\"")
