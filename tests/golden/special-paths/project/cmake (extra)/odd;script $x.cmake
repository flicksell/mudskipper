# Escape hatch with an awkward file name. Proves it was included.
if(NOT MUD_AS_DEPENDENCY)
  target_compile_definitions(test_strings PRIVATE ODD_SCRIPT_RAN=1)
endif()
