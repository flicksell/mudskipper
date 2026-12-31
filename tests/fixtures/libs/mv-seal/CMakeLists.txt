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
# As expat and libarchive: what a user of the static library has to define.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/seal.pc" "Name: seal
Description: seal
Version: 4.1.0
Cflags.private: -DSEAL_STATIC
Libs: -L${CMAKE_INSTALL_PREFIX}/lib -lssl -lcrypto
")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/seal.pc" DESTINATION lib/pkgconfig)
install(FILES openssl/ssl.h openssl/crypto.h openssl/opensslv.h DESTINATION include/openssl)
