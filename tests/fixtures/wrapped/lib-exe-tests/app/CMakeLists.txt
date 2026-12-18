add_executable(app app.cpp)
target_link_libraries(app PRIVATE calc)

add_executable(tool tool.cpp)
set_target_properties(tool PROPERTIES OUTPUT_NAME calc-tool)
target_link_libraries(tool PRIVATE calc)
