# Runs at the end of the project's CMakeLists.txt, so every target of both places exists.
target_link_libraries(mixed PUBLIC core)
target_compile_definitions(late INTERFACE LATE_REACHED)
target_link_libraries(bin_tool PRIVATE late)
