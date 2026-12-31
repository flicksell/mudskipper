file(COPY "${MUD_PROJECT_DIR}/keybindings.conf" DESTINATION "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
if(UNIX)
  target_link_libraries(${MUD_LIB} PUBLIC ${CMAKE_DL_LIBS} m)
endif()
