# mud-seed.cmake: the check of a compiler seed. Rules: docs/contracts/toolchain.md, "Compiler
# seeds".
#
# mud copies it into CMakeFiles/<version>/ of a build folder it seeds with an earlier compiler
# detection, and every seeded CMake<LANG>Compiler.cmake includes it first. The seed applies only
# while every variable compiler detection could read (every CMAKE_ variable but the ones below,
# which name this build's folders, project, install or toolchain file, whose text is in the seed's
# key, or which CMake warns about when read) has the value it had where the seed was
# made, in an empty project with the same CMake, compilers, toolchain file and environment.
# Otherwise this configure stops at once and mud runs it again without the seed.
#
# mud fills in the two placeholders below: the seeded languages, and the variables where the seed
# was made, as a bracket argument. While the seed is made the second is "", and the variables are
# written to mud-seed-snapshot.txt instead.

# A try_compile() project reads the same files, and is not checked.
get_property(_mud_seed_in_try_compile GLOBAL PROPERTY IN_TRY_COMPILE)
if(NOT _mud_seed_in_try_compile)
  # "" before the first seeded language of this configure, then "checked" or "reused".
  get_property(_mud_seed_state GLOBAL PROPERTY _MUD_SEED_STATE)
  if(NOT DEFINED _mud_seed_state)
    set(_mud_seed_state "")
  endif()
  if(_mud_seed_state STREQUAL "" AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/mud-seed-loaded.txt")
    # A later configure of a folder whose first configure took the seed. CMake reuses the
    # detection a folder holds, whatever changed since, and so does this.
    set(_mud_seed_state "reused")
  elseif(_mud_seed_state STREQUAL "")
    get_cmake_property(_mud_seed_names VARIABLES)
    get_cmake_property(_mud_seed_cached CACHE_VARIABLES)
    list(APPEND _mud_seed_names ${_mud_seed_cached})
    list(FILTER _mud_seed_names INCLUDE REGEX "^_?CMAKE_")
    list(FILTER _mud_seed_names EXCLUDE REGEX "^CMAKE_(BINARY_DIR|SOURCE_DIR|HOME_DIRECTORY|CACHEFILE_DIR|PLATFORM_INFO_DIR|FIND_PACKAGE_REDIRECTS_DIR|CURRENT_[A-Z_]+|PARENT_LIST_FILE|PROJECT_[A-Z_]+|MINIMUM_REQUIRED_VERSION|BUILD_TYPE|INSTALL_[A-Z_]+|EXPORT_[A-Z_]+|PREFIX_PATH|TOOLCHAIN_FILE|POLICY_VERSION_MINIMUM|MATCH_[0-9]+|MATCH_COUNT|WARN_DEPRECATED|ERROR_DEPRECATED)$")
    list(FILTER _mud_seed_names EXCLUDE REGEX "^_CMAKE_(INPUT|SYSTEM)_TOOLCHAIN_FILE$")
    list(REMOVE_DUPLICATES _mud_seed_names)
    list(SORT _mud_seed_names)
    set(_mud_seed_text "")
    foreach(_mud_seed_name IN LISTS _mud_seed_names)
      string(APPEND _mud_seed_text "${_mud_seed_name}=${${_mud_seed_name}}\n")
    endforeach()
    set(_mud_seed_expected @MUD_SEED_VARIABLES@)
    if(_mud_seed_expected STREQUAL "")
      file(WRITE "${CMAKE_CURRENT_LIST_DIR}/mud-seed-snapshot.txt" "${_mud_seed_text}")
    elseif(NOT _mud_seed_text STREQUAL _mud_seed_expected)
      # The variables that differ, for the log.
      string(REPLACE ";" "\;" _mud_seed_text "${_mud_seed_text}")
      string(REPLACE ";" "\;" _mud_seed_expected "${_mud_seed_expected}")
      string(REPLACE "\n" ";" _mud_seed_text "${_mud_seed_text}")
      string(REPLACE "\n" ";" _mud_seed_expected "${_mud_seed_expected}")
      list(REMOVE_ITEM _mud_seed_text "")
      list(REMOVE_ITEM _mud_seed_expected "")
      set(_mud_seed_refused "${_mud_seed_text}")
      list(REMOVE_ITEM _mud_seed_refused ${_mud_seed_expected})
      list(REMOVE_ITEM _mud_seed_expected ${_mud_seed_text})
      list(TRANSFORM _mud_seed_refused PREPEND "here:   ")
      list(TRANSFORM _mud_seed_expected PREPEND "seeded: ")
      list(APPEND _mud_seed_refused ${_mud_seed_expected})
      list(JOIN _mud_seed_refused "\n" _mud_seed_refused)
      string(PREPEND _mud_seed_refused "these variables differ from the seed's:\n")
    endif()
    set(_mud_seed_state "checked")
  else()
    # A language enabled after the first ones, by a later project() or enable_language() call:
    # what the project set in between may change its detection.
    foreach(_mud_seed_lang IN ITEMS @MUD_SEED_LANGUAGES@)
      if(_mud_seed_state STREQUAL "checked" AND CMAKE_${_mud_seed_lang}_INFORMATION_LOADED)
        set(_mud_seed_refused "a language was enabled after the first ones")
      endif()
    endforeach()
  endif()
  set_property(GLOBAL PROPERTY _MUD_SEED_STATE "${_mud_seed_state}")
  if(DEFINED _mud_seed_refused)
    file(WRITE "${CMAKE_BINARY_DIR}/CMakeFiles/mud-seed-refused.txt" "${_mud_seed_refused}")
    message(FATAL_ERROR "mud: the compiler seed does not apply to this configure, which mud "
      "runs again without it: ${_mud_seed_refused}")
  endif()
  if(_mud_seed_state STREQUAL "checked")
    # After the configure mud removes the seeded files of the languages not listed here.
    get_filename_component(_mud_seed_name "${CMAKE_PARENT_LIST_FILE}" NAME)
    file(APPEND "${CMAKE_CURRENT_LIST_DIR}/mud-seed-loaded.txt" "${_mud_seed_name}\n")
  endif()
  unset(_mud_seed_lang)
  unset(_mud_seed_names)
  unset(_mud_seed_cached)
  unset(_mud_seed_name)
  unset(_mud_seed_text)
  unset(_mud_seed_expected)
  unset(_mud_seed_state)
endif()
unset(_mud_seed_in_try_compile)
