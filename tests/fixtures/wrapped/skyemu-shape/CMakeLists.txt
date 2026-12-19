# The shape of SkyEmu's top-level CMakeLists.txt: its only project() calls are in the branches of
# an if, and what follows looks packages up.
cmake_minimum_required(VERSION 3.15)
if(APPLE AND (NOT IOS) AND (NOT ANDROID))
  set(MACOS 1)
endif()
if(MACOS OR IOS)
  project(SkyEmuShape C CXX)
  if(IOS)
    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -x objective-c")
  endif()
else()
  project(SkyEmuShape C CXX)
endif()

set(CMAKE_CXX_STANDARD 11)
if(NOT IOS)
  find_package(Threads)
endif()

add_executable(skyemu_shape main.cpp)
