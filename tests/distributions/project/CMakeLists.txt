# An existing project as many are: one library through find_package, another through pkg-config,
# both the distribution's.
cmake_minimum_required(VERSION 3.16)
project(reader LANGUAGES CXX)

find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(EXPAT REQUIRED IMPORTED_TARGET expat)

add_executable(reader main.cpp)
target_link_libraries(reader PRIVATE ZLIB::ZLIB PkgConfig::EXPAT)
