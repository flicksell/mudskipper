cmake_minimum_required(VERSION 3.15)
project(proxy-libintl VERSION 0.5 LANGUAGES C)

# The stub alone: it looks for no libintl at run time.
add_library(intl STATIC libintl.c)
set_target_properties(intl PROPERTIES C_STANDARD 99 EXPORT_NAME proxy-libintl)
target_compile_definitions(intl PRIVATE STUB_ONLY)
# On Windows its header declares functions of a DLL without this.
target_compile_definitions(intl PUBLIC $<$<PLATFORM_ID:Windows>:G_INTL_STATIC_COMPILATION>)
if(WIN32)
  set(cflags -DG_INTL_STATIC_COMPILATION)
endif()
target_include_directories(intl PUBLIC $<INSTALL_INTERFACE:include>)

file(CONFIGURE OUTPUT proxy-libintl.pc @ONLY CONTENT [[
prefix=${pcfiledir}/../..
libdir=${prefix}/lib
includedir=${prefix}/include

Name: proxy-libintl
Description: Stub libintl implementation
Version: @PROJECT_VERSION@
Libs: -L${libdir} -lintl
Cflags: -I${includedir} @cflags@
]])
install(FILES libintl.h DESTINATION include)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/proxy-libintl.pc DESTINATION lib/pkgconfig)
install(TARGETS intl EXPORT proxy-libintl-config DESTINATION lib)
install(EXPORT proxy-libintl-config NAMESPACE proxy-libintl:: DESTINATION lib/cmake/proxy-libintl)
