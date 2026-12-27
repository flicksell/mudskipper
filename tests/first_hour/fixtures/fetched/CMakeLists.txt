cmake_minimum_required(VERSION 3.20)
project(fetched CXX)

include(FetchContent)
FetchContent_Declare(fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt
  GIT_TAG 11.2.0)
FetchContent_MakeAvailable(fmt)

find_package(ZLIB)
add_executable(fetched main.cpp)
target_compile_features(fetched PRIVATE cxx_std_17)
target_link_libraries(fetched PRIVATE fmt::fmt)
if(ZLIB_FOUND)
  target_link_libraries(fetched PRIVATE ZLIB::ZLIB)
  target_compile_definitions(fetched PRIVATE HAVE_ZLIB)
endif()
