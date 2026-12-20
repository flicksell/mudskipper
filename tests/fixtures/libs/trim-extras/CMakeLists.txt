cmake_minimum_required(VERSION 3.20)
project(trim_extras VERSION 1.0.0 LANGUAGES CXX)

include(GNUInstallDirs)

# What trimming switches (interception.md, "Trimming"), and what it leaves alone.
option(TRIMX_BUILD_TESTS "Build the tests" ON)
option(TRIMX_BUILD_EXAMPLES "Build the examples" ON)
option(TRIMX_DISABLE_DOCS "Do not install the documentation" OFF)
option(TRIMX_BUILD_TOOLS "Build the code generator" ON)
option(TRIMX_FEATURE "Enable the feature" ON)

if(TRIMX_BUILD_TESTS)
  # A test framework no package provides: the configure stops here while the tests are on.
  find_package(TrimxTestFramework REQUIRED)
endif()

add_library(trim-extras src/trim_extras.cpp)
target_include_directories(trim-extras PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)
if(TRIMX_FEATURE)
  target_compile_definitions(trim-extras PRIVATE TRIMX_FEATURE_VALUE=1)
endif()

if(TRIMX_BUILD_EXAMPLES)
  add_executable(trimx-example examples/broken.cpp) # does not compile
endif()

if(TRIMX_BUILD_TOOLS)
  add_executable(trimx-gen tools/gen.cpp)
  install(TARGETS trimx-gen RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

if(NOT TRIMX_DISABLE_DOCS)
  install(FILES README.txt DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

install(TARGETS trim-extras EXPORT trim-extras-targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT trim-extras-targets
    NAMESPACE trim-extras::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/trim-extras
)
install(FILES cmake/trim-extras-config.cmake DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/trim-extras)
