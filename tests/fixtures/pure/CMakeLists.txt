cmake_minimum_required(VERSION 3.20)
project(Viewer VERSION 1.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
option(VIEWER_TRACE "Say what is done" OFF)

find_package(basic-leaf REQUIRED)
find_package(Kit REQUIRED)

configure_file(src/version.h.in version.h)

add_library(image STATIC src/image.cpp src/scale.cpp)
target_include_directories(image PUBLIC include PRIVATE src)
target_compile_definitions(image PUBLIC IMAGE_MAX=64 PRIVATE IMAGE_BUILD $<$<CONFIG:Debug>:IMAGE_CHECKS>)
target_link_libraries(image PRIVATE Kit::widget)
if(WIN32)
  target_sources(image PRIVATE src/pipe_win32.cpp)
  target_link_libraries(image PRIVATE ws2_32)
  target_compile_definitions(image PUBLIC NOMINMAX)
else()
  target_sources(image PRIVATE src/pipe_posix.cpp)
endif()

add_executable(viewer apps/viewer.cpp)
target_include_directories(viewer PRIVATE third_party/stb ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(viewer PRIVATE USE_SSL "TITLE=\"a viewer\"")
target_link_libraries(viewer PRIVATE image basic-leaf::basic-leaf)
if(VIEWER_TRACE)
  target_sources(viewer PRIVATE apps/trace.cpp)
endif()

enable_testing()
add_executable(image_test checks/image_test.cpp)
target_link_libraries(image_test PRIVATE image)
add_test(NAME ImageTest COMMAND image_test)
add_test(NAME smoke COMMAND viewer --check ${CMAKE_CURRENT_SOURCE_DIR}/apps/viewer.cpp
  WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/apps)

install(TARGETS viewer)
install(FILES README.txt DESTINATION share/viewer)
