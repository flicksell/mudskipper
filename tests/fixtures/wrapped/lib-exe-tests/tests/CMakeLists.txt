add_executable(calc_test calc_test.cpp)
target_link_libraries(calc_test PRIVATE calc)
add_test(NAME adds COMMAND calc_test adds)
add_test(NAME "adds negative" COMMAND calc_test negative)
# Fails while a file called fail.txt is at the project root.
add_test(NAME checks COMMAND calc_test checks WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")
