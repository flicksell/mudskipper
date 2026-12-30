cmake_minimum_required(VERSION 3.5)
project(msvc_debug_flags LANGUAGES NONE)
# As libgit2 and assimp: their own flags after the ones that are there.
set(CMAKE_C_FLAGS_DEBUG "${CMAKE_C_FLAGS_DEBUG} /Zi /Od /D_DEBUG /RTC1 /MDd")
add_subdirectory(below)
# In place of the ones that are there.
set(CMAKE_CXX_FLAGS_DEBUG "/Od /Ob0 /RTCsu /Zi")
# As CMake does under CMP0184, when it enables a language.
set(CMAKE_MSVC_RUNTIME_CHECKS_DEFAULT "$<$<CONFIG:Debug>:StackFrameErrorCheck>")
message(STATUS "R checks=<${CMAKE_MSVC_RUNTIME_CHECKS_DEFAULT}>")
message(STATUS "R c=<${CMAKE_C_FLAGS_DEBUG}>")
message(STATUS "R cxx=<${CMAKE_CXX_FLAGS_DEBUG}>")
set(CMAKE_CXX_FLAGS_DEBUG "/O1 /Zi")
message(STATUS "R chosen=<${CMAKE_CXX_FLAGS_DEBUG}>")
