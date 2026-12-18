cmake_minimum_required(VERSION 3.28)
project(fetch_unknown LANGUAGES NONE)
include(FetchContent)
# The name is that of a known package; the URL is another project's.
FetchContent_Declare(alpha URL https://github.com/other/alpha-ng/archive/1.0.tar.gz)
FetchContent_MakeAvailable(alpha)
message(STATUS "R not reached")
