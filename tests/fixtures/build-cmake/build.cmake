set(_has_project_dir 0)
if(EXISTS "${MUD_PROJECT_DIR}/mud.toml")
  set(_has_project_dir 1)
endif()

set(_has_bins 0)
if(MUD_BINS)
  set(_has_bins 1)
endif()

foreach(_mud_t IN LISTS MUD_TARGETS)
  target_compile_definitions(${_mud_t} PRIVATE
    FROM_BUILD_CMAKE=1
    HAS_PROJECT_DIR=${_has_project_dir}
    HAS_MUD_BINS=${_has_bins}
    HOOK_PKG=${MUD_PACKAGE_NAME}
    HOOK_VER=${MUD_PACKAGE_VERSION}
    HOOK_PROFILE=${MUD_PROFILE}
  )
endforeach()
