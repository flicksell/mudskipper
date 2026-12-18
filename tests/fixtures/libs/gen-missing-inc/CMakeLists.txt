cmake_minimum_required(VERSION 3.16)
project(gen_missing_inc VERSION 1.0.0 LANGUAGES CXX)

# Four hand-written packages: one whose target names an include folder that is not installed,
# one healthy, one linking a target nothing defines, one linking Threads::Threads without
# looking Threads up.
include(GNUInstallDirs)
add_library(gen_missing_inc STATIC src/gen_missing_inc.cpp)
add_library(gen_missing_inc_extra STATIC src/gen_missing_inc_extra.cpp)
target_include_directories(gen_missing_inc PRIVATE include)
target_include_directories(gen_missing_inc_extra PRIVATE include)
install(TARGETS gen_missing_inc gen_missing_inc_extra ARCHIVE DESTINATION lib)
install(DIRECTORY include/ DESTINATION include)
foreach(name GenMissingInc GenMissingIncExtra GenMissingIncLink GenMissingIncThreads)
  install(FILES cmake/${name}Config.cmake DESTINATION lib/cmake/${name})
endforeach()
