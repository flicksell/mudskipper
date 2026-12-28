# As libusb: a library and its header, with no CMake package, shared when CMake is told so.
cmake_minimum_required(VERSION 3.20)
project(pike VERSION 1.0.30 LANGUAGES C)
add_library(pike pike.c)
set_target_properties(pike PROPERTIES VERSION 1.0.30 SOVERSION 0 WINDOWS_EXPORT_ALL_SYMBOLS ON)
install(TARGETS pike RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES pike.h DESTINATION include)
