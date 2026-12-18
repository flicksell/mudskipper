# mud-hook.cmake -- SPIKE, throwaway.
#
# Passed to a configure through CMAKE_PROJECT_TOP_LEVEL_INCLUDES. Registers a
# dependency provider for find_package and FetchContent_MakeAvailable.
#
# Reads   <MUD_STATE_DIR>/mud-known.cmake   packages available from the store
#         <MUD_STATE_DIR>/mud-policy.cmake  system allowlist, root manifest names
# Writes  <MUD_STATE_DIR>/mud-requests.json every lookup seen and how it was answered
#
# Differences from docs/contracts/interception.md are deliberate and explained
# in REPORT.md. The big one: "not found" is produced by a stub config file in
# CMAKE_FIND_PACKAGE_REDIRECTS_DIR, because CMAKE_DISABLE_FIND_PACKAGE_<Name>
# set from inside a provider has no effect on the lookup in progress.

cmake_policy(PUSH)
cmake_policy(VERSION 3.24...4.1)

if(NOT DEFINED MUD_STATE_DIR)
  get_filename_component(MUD_STATE_DIR "${CMAKE_BINARY_DIR}/.." ABSOLUTE)
endif()
if(NOT DEFINED MUD_NOT_FOUND_MODE)
  # stub    : stub config in the redirects directory (what works)
  # disable : CMAKE_DISABLE_FIND_PACKAGE_<Name>, as the draft says (does not work)
  set(MUD_NOT_FOUND_MODE "stub")
endif()

set(MUD_KNOWN "")
set(MUD_SYSTEM_ALLOWLIST "")
set(MUD_ROOT_NAMES "")
include("${MUD_STATE_DIR}/mud-known.cmake" OPTIONAL)
include("${MUD_STATE_DIR}/mud-policy.cmake" OPTIONAL)

set_property(GLOBAL PROPERTY MUD_REQUESTS "")
set_property(GLOBAL PROPERTY MUD_DEPTH 0)
file(WRITE "${MUD_STATE_DIR}/mud-requests.json" "[]\n")

function(_mud_json_escape out str)
  string(REPLACE "\\" "\\\\" s "${str}")
  string(REPLACE "\"" "\\\"" s "${s}")
  string(REPLACE "\n" "\\n" s "${s}")
  string(REPLACE "\t" " " s "${s}")
  set(${out} "${s}" PARENT_SCOPE)
endfunction()

function(_mud_json_list out)
  set(items "")
  foreach(a IN LISTS ARGN)
    _mud_json_escape(e "${a}")
    list(APPEND items "\"${e}\"")
  endforeach()
  list(JOIN items "," joined)
  set(${out} "[${joined}]" PARENT_SCOPE)
endfunction()

# Appends one entry and rewrites the whole file, so the log survives a configure
# that stops with an error straight afterwards.
function(_mud_record method name answer found url targets)
  set(required false)
  set(quiet false)
  set(mode "default")
  set(version "")
  if("REQUIRED" IN_LIST ARGN)
    set(required true)
  endif()
  if("QUIET" IN_LIST ARGN)
    set(quiet true)
  endif()
  if("CONFIG" IN_LIST ARGN OR "NO_MODULE" IN_LIST ARGN)
    set(mode "config")
  elseif("MODULE" IN_LIST ARGN)
    set(mode "module")
  endif()
  if(method STREQUAL "find_package")
    list(LENGTH ARGN n)
    if(n GREATER 0)
      list(GET ARGN 0 first)
      if(first MATCHES "^[0-9]")
        set(version "${first}")
      endif()
    endif()
  else()
    set(required true)
  endif()
  if(found)
    set(found true)
  else()
    set(found false)
  endif()
  _mud_json_escape(e_name "${name}")
  _mud_json_escape(e_url "${url}")
  _mud_json_escape(e_file "${CMAKE_CURRENT_LIST_FILE}")
  _mud_json_list(e_args ${ARGN})
  _mud_json_list(e_targets ${targets})
  set(entry "{\"method\":\"${method}\",\"name\":\"${e_name}\",\"required\":${required},\"quiet\":${quiet},\"mode\":\"${mode}\",\"version\":\"${version}\",\"url\":\"${e_url}\",\"answer\":\"${answer}\",\"found\":${found},\"targets\":${e_targets},\"from\":\"${e_file}\",\"args\":${e_args}}")
  get_property(all GLOBAL PROPERTY MUD_REQUESTS)
  if(all STREQUAL "")
    set(all "${entry}")
  else()
    string(APPEND all ",\n${entry}")
  endif()
  set_property(GLOBAL PROPERTY MUD_REQUESTS "${all}")
  file(WRITE "${MUD_STATE_DIR}/mud-requests.json" "[\n${all}\n]\n")
endfunction()

# Which imported targets did a lookup create? Nested lookups (find_dependency
# inside a config file) are subtracted, so each target is attributed once.
function(_mud_push)
  get_property(depth GLOBAL PROPERTY MUD_DEPTH)
  get_directory_property(before IMPORTED_TARGETS)
  set_property(GLOBAL PROPERTY MUD_BEFORE_${depth} "${before}")
  set_property(GLOBAL PROPERTY MUD_CHILD_${depth} "")
  math(EXPR depth "${depth}+1")
  set_property(GLOBAL PROPERTY MUD_DEPTH ${depth})
endfunction()

function(_mud_pop out)
  get_property(depth GLOBAL PROPERTY MUD_DEPTH)
  math(EXPR depth "${depth}-1")
  set_property(GLOBAL PROPERTY MUD_DEPTH ${depth})
  get_directory_property(after IMPORTED_TARGETS)
  get_property(before GLOBAL PROPERTY MUD_BEFORE_${depth})
  get_property(child GLOBAL PROPERTY MUD_CHILD_${depth})
  set(inclusive "${after}")
  if(before)
    list(REMOVE_ITEM inclusive ${before})
  endif()
  set(own "${inclusive}")
  if(child)
    list(REMOVE_ITEM own ${child})
  endif()
  if(depth GREATER 0)
    math(EXPR parent "${depth}-1")
    set_property(GLOBAL APPEND PROPERTY MUD_CHILD_${parent} ${inclusive})
  endif()
  set(${out} "${own}" PARENT_SCOPE)
endfunction()

function(_mud_classify name)
  string(TOLOWER "${name}" lc)
  set(_mud_kind "none" PARENT_SCOPE)
  if(DEFINED MUD_KNOWN_${lc}_PREFIX)
    set(_mud_kind "store" PARENT_SCOPE)
    set(_mud_dir "${MUD_KNOWN_${lc}_DIR}" PARENT_SCOPE)
    set(_mud_mode "${MUD_KNOWN_${lc}_MODE}" PARENT_SCOPE)
    set(_mud_prefix "${MUD_KNOWN_${lc}_PREFIX}" PARENT_SCOPE)
  elseif("${name}" IN_LIST MUD_SYSTEM_ALLOWLIST)
    set(_mud_kind "system" PARENT_SCOPE)
  endif()
endfunction()

# Installed config files of static libraries routinely name targets of their own
# dependencies without calling find_dependency (SDL3_image -> SDL3::Headers,
# freetype -> ZLIB::ZLIB). Before answering a lookup from the store, load the
# packages of everything that entry was built against, dependencies first.
function(_mud_preload name)
  string(TOLOWER "${name}" lc)
  set(pkg "${MUD_KNOWN_${lc}_PKG}")
  get_property(done DIRECTORY PROPERTY "MUD_PRELOADED_${pkg}")
  if(done OR pkg STREQUAL "")
    return()
  endif()
  set_property(DIRECTORY PROPERTY "MUD_PRELOADED_${pkg}" TRUE)
  foreach(find IN LISTS MUD_PKG_${pkg}_REQUIRES)
    find_package(${find} QUIET)
  endforeach()
endfunction()

# The "not found" answer. A config file in the redirects directory is consulted
# before anything else in every find_package mode, and one that sets
# <Name>_FOUND to FALSE ends the lookup: no Find module, no further search.
function(_mud_stub name)
  cmake_parse_arguments(PARSE_ARGV 1 A
    "EXACT;QUIET;REQUIRED;MODULE;CONFIG;NO_MODULE;GLOBAL;NO_POLICY_SCOPE;BYPASS_PROVIDER;NO_DEFAULT_PATH"
    "REGISTRY_VIEW"
    "COMPONENTS;OPTIONAL_COMPONENTS;NAMES;CONFIGS;HINTS;PATHS;PATH_SUFFIXES")
  set(names "${name}" ${A_NAMES})
  list(REMOVE_DUPLICATES names)
  foreach(n IN LISTS names)
    file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${n}Config.cmake"
      "set(${name}_FOUND FALSE)\nset(${name}_NOT_FOUND_MESSAGE \"mud: '${name}' is not a dependency of this build (declare it in mud.toml, or switch the feature off)\")\n")
    file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${n}ConfigVersion.cmake"
      "set(PACKAGE_VERSION \"\${PACKAGE_FIND_VERSION}\")\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\n")
  endforeach()
endfunction()

function(_mud_normalize_url out url)
  string(TOLOWER "${url}" u)
  string(REGEX REPLACE "^[a-z+]+://" "" u "${u}")
  string(REGEX REPLACE "^[^/@]+@" "" u "${u}")
  string(REGEX REPLACE "^([^/:]+):" "\\1/" u "${u}")
  if(u MATCHES "^([^/]+/[^/]+/[^/]+)")
    set(u "${CMAKE_MATCH_1}")
  endif()
  string(REGEX REPLACE "\\.git$" "" u "${u}")
  set(${out} "${u}" PARENT_SCOPE)
endfunction()

# FetchContent_MakeAvailable(<name>). A function, not a macro: everything a
# FetchContent consumer relies on afterwards is global (targets, population state).
function(_mud_fetchcontent name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "SOURCE_DIR;BINARY_DIR;GIT_REPOSITORY;GIT_TAG;SOURCE_SUBDIR" "URL;FIND_PACKAGE_ARGS")
  set(url "${A_GIT_REPOSITORY}")
  if(url STREQUAL "" AND A_URL)
    list(GET A_URL 0 url)
  endif()
  string(TOLOWER "${name}" lc)
  string(TOUPPER "${name}" uc)
  set(pkg "")
  set(how "")
  if(NOT url STREQUAL "")
    _mud_normalize_url(key "${url}")
    if(DEFINED "MUD_URL_${key}")
      set(pkg "${MUD_URL_${key}}")
      set(how "url")
    endif()
  endif()
  if(pkg STREQUAL "" AND DEFINED MUD_KNOWN_${lc}_PKG)
    set(pkg "${MUD_KNOWN_${lc}_PKG}")
    set(how "name")
  endif()

  if(NOT pkg STREQUAL "" AND DEFINED MUD_PKG_${pkg}_PREFIX)
    set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL TRUE)
    foreach(find IN LISTS MUD_PKG_${pkg}_REQUIRES)
      find_package(${find} QUIET GLOBAL)
    endforeach()
    get_directory_property(before IMPORTED_TARGETS)
    foreach(find IN LISTS MUD_PKG_${pkg}_FINDS)
      string(TOLOWER "${find}" flc)
      if(NOT "${MUD_KNOWN_${flc}_DIR}" STREQUAL "")
        set(${find}_DIR "${MUD_KNOWN_${flc}_DIR}")
      endif()
      set(${find}_ROOT "${MUD_PKG_${pkg}_PREFIX}")
      # A FetchContent consumer wants the library's own target names, which only
      # its config file has (PNG::png_static, freetype); a Find module that ships
      # with CMake defines its own (PNG::PNG, Freetype::Freetype). So: config
      # first where there is one, then the default lookup for the rest.
      if(NOT "${MUD_KNOWN_${flc}_DIR}" STREQUAL "" AND NOT "${MUD_KNOWN_${flc}_MODE}" STREQUAL "MODULE"
         AND NOT MUD_FETCHCONTENT_DEFAULT_MODE)
        find_package(${find} CONFIG QUIET GLOBAL)
      endif()
      find_package(${find} QUIET GLOBAL)
    endforeach()
    get_directory_property(after IMPORTED_TARGETS)
    if(before)
      list(REMOVE_ITEM after ${before})
    endif()
    # A subdirectory build usually defines both `foo` and `ns::foo`; an installed
    # package only `ns::foo`. Give consumers the short name too.
    set(made "")
    foreach(t IN LISTS after)
      if(t MATCHES "^.+::([^:]+)$")
        set(short "${CMAKE_MATCH_1}")
        if(NOT TARGET ${short})
          get_target_property(type ${t} TYPE)
          get_target_property(global ${t} IMPORTED_GLOBAL)
          if(global)
            if(type STREQUAL "EXECUTABLE")
              add_executable(${short} ALIAS ${t})
            else()
              add_library(${short} ALIAS ${t})
            endif()
            list(APPEND made "${short}=${t}")
          endif()
        endif()
      endif()
    endforeach()
    # Explicit aliases from the name map: "alias=target" pairs.
    foreach(pair IN LISTS MUD_PKG_${pkg}_ALIASES)
      if(pair MATCHES "^([^=]+)=(.+)$")
        if(NOT TARGET ${CMAKE_MATCH_1} AND TARGET ${CMAKE_MATCH_2})
          add_library(${CMAKE_MATCH_1} ALIAS ${CMAKE_MATCH_2})
          list(APPEND made "${pair}")
        endif()
      endif()
    endforeach()
    include(FetchContent)
    FetchContent_SetPopulated(${name}
      SOURCE_DIR "${MUD_PKG_${pkg}_SOURCE}"
      BINARY_DIR "${A_BINARY_DIR}")
    _mud_record(fetchcontent "${name}" "store-by-${how}" TRUE "${url}" "${after};ALIASES;${made}" ${ARGN})
  elseif(DEFINED MUD_VENDOR_${lc}_SOURCE)
    # The library builds its own copy, but from sources mud fetched and pinned.
    set(FETCHCONTENT_SOURCE_DIR_${uc} "${MUD_VENDOR_${lc}_SOURCE}" CACHE PATH "" FORCE)
    _mud_record(fetchcontent "${name}" "vendor" TRUE "${url}" "" ${ARGN})
  else()
    _mud_record(fetchcontent "${name}" "not_found" FALSE "${url}" "" ${ARGN})
    message(FATAL_ERROR "mud: FetchContent dependency '${name}' (${url}) is not available from the store")
  endif()
endfunction()

# A macro, because find_package results are variables in the caller's scope.
# Nested lookups re-enter this macro and overwrite its variables, so nothing
# after the inner find_package call may read a variable set before it.
macro(mud_provide_dependency method dep_name)
  if("${method}" STREQUAL "FIND_PACKAGE")
    _mud_classify("${dep_name}")
    if(_mud_kind STREQUAL "store")
      # Preloading re-enters this macro for other packages and overwrites _mud_*,
      # so classify again afterwards.
      _mud_preload("${dep_name}")
      _mud_classify("${dep_name}")
      if(NOT "${_mud_dir}" STREQUAL "")
        set(${dep_name}_DIR "${_mud_dir}")
      endif()
      set(${dep_name}_ROOT "${_mud_prefix}")
      # Name-map field: answer this name with CMake's own Find module, never the
      # package's config file (zlib 1.3.2 built static-only installs a config that
      # stops with an error; a project with CMAKE_FIND_PACKAGE_PREFER_CONFIG hits it).
      set(_mud_args ${ARGN})
      if(_mud_mode STREQUAL "MODULE")
        list(REMOVE_ITEM _mud_args CONFIG NO_MODULE)
        list(APPEND _mud_args MODULE)
      endif()
      _mud_push()
      find_package(${dep_name} ${_mud_args} BYPASS_PROVIDER)
      _mud_pop(_mud_targets)
      if(${dep_name}_FOUND)
        _mud_record(find_package "${dep_name}" "store" TRUE "" "${_mud_targets}" ${ARGN})
      else()
        # Known to mud but this lookup did not accept it (version, components).
        # Do not let the built-in search try the machine next.
        _mud_stub("${dep_name}" ${ARGN})
        _mud_record(find_package "${dep_name}" "store-rejected" FALSE "" "" ${ARGN})
      endif()
    elseif(_mud_kind STREQUAL "system")
      _mud_push()
      find_package(${dep_name} ${ARGN} BYPASS_PROVIDER)
      _mud_pop(_mud_targets)
      _mud_record(find_package "${dep_name}" "system" "${${dep_name}_FOUND}" "" "${_mud_targets}" ${ARGN})
    else()
      if(MUD_NOT_FOUND_MODE STREQUAL "disable")
        set(CMAKE_DISABLE_FIND_PACKAGE_${dep_name} TRUE)
      else()
        _mud_stub("${dep_name}" ${ARGN})
      endif()
      _mud_record(find_package "${dep_name}" "not_found" FALSE "" "" ${ARGN})
    endif()
  elseif("${method}" STREQUAL "FETCHCONTENT_MAKEAVAILABLE_SERIAL")
    _mud_fetchcontent("${dep_name}" ${ARGN})
  endif()
endmacro()

cmake_language(SET_DEPENDENCY_PROVIDER mud_provide_dependency
  SUPPORTED_METHODS FIND_PACKAGE FETCHCONTENT_MAKEAVAILABLE_SERIAL)

cmake_policy(POP)
