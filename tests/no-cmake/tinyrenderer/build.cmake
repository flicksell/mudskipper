find_package(OpenMP)
if(OpenMP_CXX_FOUND)
  target_link_libraries(bin_tinyrenderer PRIVATE OpenMP::OpenMP_CXX)
endif()
