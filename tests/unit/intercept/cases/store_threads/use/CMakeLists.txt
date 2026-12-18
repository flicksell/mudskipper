add_executable(use "${CMAKE_BINARY_DIR}/main.c")
target_link_libraries(use PRIVATE Harf::harf)
