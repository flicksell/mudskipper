if(APPLE)
  find_file(VULKAN_DRIVER MoltenVK_icd.json PATH_SUFFIXES share/vulkan/icd.d REQUIRED)
  target_compile_definitions(render PRIVATE VULKAN_DRIVER="${VULKAN_DRIVER}")
endif()
