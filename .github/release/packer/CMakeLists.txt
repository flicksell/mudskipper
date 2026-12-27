# The existing project of the release smoke tests: it uses a library when it finds one.
cmake_minimum_required(VERSION 3.16)
project(packer LANGUAGES CXX)

add_executable(packer main.cpp)
find_package(ZLIB)
if(ZLIB_FOUND)
  target_link_libraries(packer PRIVATE ZLIB::ZLIB)
  target_compile_definitions(packer PRIVATE WITH_ZLIB)
endif()
