# Question 5: what still reaches Homebrew, /usr/local and other machine state
# under the search restrictions. No dependency provider here on purpose: this is
# about the routes a provider cannot see.
cmake_minimum_required(VERSION 3.24)
project(q5 LANGUAGES C CXX)
macro(r what)
  message(STATUS "RESULT ${what}: ${${what}}")
endmacro()
find_library(LIB_brotlidec brotlidec)          # Homebrew only
find_library(LIB_png png)                      # Homebrew only
find_library(LIB_z z)                          # SDK (and Homebrew keg)
find_library(LIB_MoltenVK MoltenVK)            # /usr/local/lib
find_path(INC_png_h png.h)                     # Homebrew
find_path(INC_vulkan_h vulkan/vulkan.h)        # /usr/local/include
find_file(FILE_openssl openssl/ssl.h)          # Homebrew
find_library(FW_Cocoa Cocoa)                   # SDK framework: should be found
find_library(FW_Python Python)                 # /Library/Frameworks/Python.framework: not SDK
find_program(PROG_pkgconfig pkg-config)        # Homebrew
find_program(PROG_nasm nasm)                   # Homebrew
find_program(PROG_git git)                     # /usr/bin
find_program(PROG_python3 python3)
foreach(v LIB_brotlidec LIB_png LIB_z LIB_MoltenVK INC_png_h INC_vulkan_h FILE_openssl FW_Cocoa FW_Python PROG_pkgconfig PROG_nasm PROG_git PROG_python3)
  r(${v})
endforeach()
# find_package without a provider: what the built-in search alone would do
find_package(fmt CONFIG QUIET)
find_package(Vulkan QUIET)
find_package(OpenSSL QUIET)
find_package(Boost CONFIG QUIET)
find_package(BZip2 QUIET)
message(STATUS "RESULT PKG_fmt: ${fmt_DIR}")
message(STATUS "RESULT PKG_Vulkan: ${Vulkan_LIBRARY}")
message(STATUS "RESULT PKG_OpenSSL: ${OPENSSL_SSL_LIBRARY}")
message(STATUS "RESULT PKG_Boost: ${Boost_DIR}")
message(STATUS "RESULT PKG_BZip2(SDK): ${BZIP2_LIBRARIES}")
find_package(Python3 QUIET COMPONENTS Interpreter)   # FindPython has a search of its own
message(STATUS "RESULT PKG_Python3: ${Python3_EXECUTABLE}")
# pkg-config
find_package(PkgConfig QUIET)
message(STATUS "RESULT PKGCONFIG_tool: ${PKG_CONFIG_EXECUTABLE}")
if(PKG_CONFIG_FOUND)
  pkg_check_modules(PC_png QUIET libpng)
  pkg_check_modules(PC_vulkan QUIET vulkan)
  message(STATUS "RESULT PC_libpng: found=${PC_png_FOUND} ${PC_png_LIBRARY_DIRS}")
  message(STATUS "RESULT PC_vulkan: found=${PC_vulkan_FOUND} ${PC_vulkan_LIBRARY_DIRS}")
endif()
# The compiler and linker have search paths of their own.
include(CheckIncludeFile)
include(CheckLibraryExists)
check_include_file(vulkan/vulkan.h CC_vulkan_h)       # /usr/local/include is a compiler default
check_include_file(png.h CC_png_h)                    # only through CPATH or -I
check_library_exists(MoltenVK vkCreateInstance "" LD_MoltenVK)   # /usr/local/lib
check_library_exists(png png_sig_cmp "" LD_png)       # only through LIBRARY_PATH
message(STATUS "RESULT CC_vulkan_h(compiler default include): ${CC_vulkan_h}")
message(STATUS "RESULT CC_png_h(CPATH): ${CC_png_h}")
message(STATUS "RESULT LD_MoltenVK(linker default): ${LD_MoltenVK}")
message(STATUS "RESULT LD_png(LIBRARY_PATH): ${LD_png}")
