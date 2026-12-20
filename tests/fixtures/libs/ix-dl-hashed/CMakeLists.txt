# A library whose configure downloads a CMake helper with its hash and includes it, as PPQSort
# fetches CPM.cmake (cmake/get_helper.cmake). The helper sets the value the library returns.
cmake_minimum_required(VERSION 3.16)
project(ix_dl_hashed VERSION 1.0.0 LANGUAGES CXX)

set(IX_HELPER_URL "http://127.0.0.1:9/helper.cmake" CACHE STRING "Where the helper is downloaded from")
set(IX_HELPER_SHA256 "" CACHE STRING "The helper's SHA-256")
include(cmake/get_helper.cmake)

add_library(ix-dl-hashed src/ix_dl_hashed.cpp)
add_library(IxDlHashed::ix-dl-hashed ALIAS ix-dl-hashed)
target_compile_definitions(ix-dl-hashed PRIVATE "IX_HELPER_VALUE=${IX_HELPER_VALUE}")
target_include_directories(ix-dl-hashed PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)
install(TARGETS ix-dl-hashed EXPORT IxDlHashedTargets ARCHIVE DESTINATION lib)
install(FILES include/ix_dl_hashed.hpp DESTINATION include)
install(EXPORT IxDlHashedTargets FILE IxDlHashedConfig.cmake NAMESPACE IxDlHashed::
    DESTINATION lib/cmake/IxDlHashed)
