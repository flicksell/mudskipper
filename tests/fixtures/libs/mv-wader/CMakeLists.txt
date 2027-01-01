# As libtiff: uses stilt where there is one, by the name of its shared library's target, and its
# package names that target without looking stilt up.
cmake_minimum_required(VERSION 3.20)
project(wader VERSION 1.0.0 LANGUAGES C)
find_package(stilt CONFIG QUIET)
add_library(wader STATIC wader.c)
target_include_directories(wader PUBLIC "$<INSTALL_INTERFACE:include>")
if(TARGET stilt::stilt)
  target_link_libraries(wader PRIVATE stilt::stilt)
  target_compile_definitions(wader PRIVATE HAVE_STILT)
endif()
install(TARGETS wader EXPORT wader DESTINATION lib)
install(FILES wader.h DESTINATION include)
install(EXPORT wader NAMESPACE wader:: FILE wader-config.cmake DESTINATION lib/cmake/wader)
