# As OpenSSL: two libraries and their headers, with no CMake package, which CMake's own FindOpenSSL
# looks for in variables of several names.
cmake_minimum_required(VERSION 3.20)
project(seal VERSION 4.1.0 LANGUAGES C)
add_library(ssl STATIC ssl.c)
add_library(crypto STATIC crypto.c)
if(WIN32)
  set_target_properties(ssl crypto PROPERTIES PREFIX lib)
endif()
install(TARGETS ssl crypto DESTINATION lib)
install(FILES openssl/ssl.h openssl/crypto.h openssl/opensslv.h DESTINATION include/openssl)
