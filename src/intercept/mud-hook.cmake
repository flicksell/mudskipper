# mud-hook.cmake: the dependency provider of every configure mud runs, passed through
# CMAKE_PROJECT_TOP_LEVEL_INCLUDES. It answers each find_package and FetchContent_MakeAvailable
# from mud's store or by an explicit decision, never from whatever is installed on the machine.
# Rules: docs/contracts/interception.md.
#
# Reads  ${MUD_HOOK_DIR}/state.cmake    what this configure may be answered from (intercept.cpp)
# Writes ${MUD_HOOK_DIR}/requests.json  every lookup, rewritten after each one

if(CMAKE_VERSION VERSION_LESS 3.28)
  message(FATAL_ERROR "mud: CMake 3.28 or newer is required; this is ${CMAKE_VERSION}")
endif()
# Lookups made from the commands below use these policies, whatever the library declares
# (CMP0074 for <Name>_ROOT, CMP0144 for <NAME>_ROOT).
cmake_policy(PUSH)
cmake_policy(VERSION 3.28...4.5)

if(NOT DEFINED MUD_HOOK_DIR)
  message(FATAL_ERROR "mud: the hook was included without MUD_HOOK_DIR")
endif()
include("${MUD_HOOK_DIR}/state.cmake")
set_property(GLOBAL PROPERTY _MUD_LOG "${MUD_HOOK_DIR}/requests.json")
set_property(GLOBAL PROPERTY _MUD_REQUEST_COUNT 0)
set_property(GLOBAL PROPERTY _MUD_DEPTH 0)
file(WRITE "${MUD_HOOK_DIR}/requests.json" "[]\n")

# --- Arguments of find_package ----------------------------------------------------------------

# Every keyword of find_package. A keyword ends the values of the one before it.
set_property(GLOBAL PROPERTY _MUD_FIND_KEYWORDS
  EXACT QUIET REQUIRED MODULE CONFIG NO_MODULE GLOBAL NO_POLICY_SCOPE BYPASS_PROVIDER
  COMPONENTS OPTIONAL_COMPONENTS NAMES CONFIGS HINTS PATHS PATH_SUFFIXES REGISTRY_VIEW
  UNWIND_INCLUDE NO_DEFAULT_PATH NO_PACKAGE_ROOT_PATH NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH
  NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY NO_CMAKE_BUILDS_PATH
  NO_CMAKE_SYSTEM_PATH NO_CMAKE_INSTALL_PREFIX NO_CMAKE_SYSTEM_PACKAGE_REGISTRY
  CMAKE_FIND_ROOT_PATH_BOTH ONLY_CMAKE_FIND_ROOT_PATH NO_CMAKE_FIND_ROOT_PATH)
# Those that exist only in the Config-mode signature: any of them makes a lookup Config mode.
set_property(GLOBAL PROPERTY _MUD_CONFIG_KEYWORDS
  CONFIG NO_MODULE NAMES CONFIGS HINTS PATHS PATH_SUFFIXES NO_DEFAULT_PATH NO_PACKAGE_ROOT_PATH
  NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY
  NO_CMAKE_BUILDS_PATH NO_CMAKE_SYSTEM_PATH NO_CMAKE_INSTALL_PREFIX
  NO_CMAKE_SYSTEM_PACKAGE_REGISTRY CMAKE_FIND_ROOT_PATH_BOTH ONLY_CMAKE_FIND_ROOT_PATH
  NO_CMAKE_FIND_ROOT_PATH)

# The values that follow `keyword` in a find_package call, up to the next keyword.
function(_mud_keyword_values out keyword)
  get_property(keywords GLOBAL PROPERTY _MUD_FIND_KEYWORDS)
  set(values "")
  set(inside FALSE)
  foreach(arg IN LISTS ARGN)
    if(arg IN_LIST keywords)
      set(inside FALSE)
      if(arg STREQUAL keyword)
        set(inside TRUE)
      endif()
    elseif(inside)
      list(APPEND values "${arg}")
    endif()
  endforeach()
  set(${out} "${values}" PARENT_SCOPE)
endfunction()

# "module" with MODULE, "config" with CONFIG, NO_MODULE or a Config-only keyword, else "default".
function(_mud_mode out)
  get_property(config_keywords GLOBAL PROPERTY _MUD_CONFIG_KEYWORDS)
  set(mode "default")
  foreach(arg IN LISTS ARGN)
    if(arg STREQUAL "MODULE")
      set(mode "module")
      break()
    elseif(arg IN_LIST config_keywords)
      set(mode "config")
    endif()
  endforeach()
  set(${out} "${mode}" PARENT_SCOPE)
endfunction()

function(_mud_has_find_module out name)
  set(found FALSE)
  foreach(dir IN LISTS CMAKE_MODULE_PATH ITEMS "${CMAKE_ROOT}/Modules")
    if(EXISTS "${dir}/Find${name}.cmake")
      set(found TRUE)
      break()
    endif()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# Whether a lookup of `name` with these arguments searches for config files only.
function(_mud_searches_config_only out name)
  _mud_mode(mode ${ARGN})
  set(result FALSE)
  if(mode STREQUAL "config")
    set(result TRUE)
  elseif(mode STREQUAL "default")
    _mud_has_find_module(has_module "${name}")
    if(NOT has_module)
      set(result TRUE)
    endif()
  endif()
  set(${out} ${result} PARENT_SCOPE)
endfunction()

# --- The request log --------------------------------------------------------------------------

function(_mud_json out value)
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(REPLACE "\n" "\\n" value "${value}")
  string(REPLACE "\r" "\\r" value "${value}")
  string(REPLACE "\t" "\\t" value "${value}")
  set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

function(_mud_json_bool out value)
  if(value)
    set(${out} "true" PARENT_SCOPE)
  else()
    set(${out} "false" PARENT_SCOPE)
  endif()
endfunction()

function(_mud_write_log)
  get_property(log GLOBAL PROPERTY _MUD_LOG)
  get_property(count GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  set(text "[")
  set(separator "\n")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
      get_property(head GLOBAL PROPERTY _MUD_REQUEST_${i}_HEAD)
      get_property(answer GLOBAL PROPERTY _MUD_REQUEST_${i}_ANSWER)
      get_property(found GLOBAL PROPERTY _MUD_REQUEST_${i}_FOUND)
      get_property(targets GLOBAL PROPERTY _MUD_REQUEST_${i}_TARGETS)
      _mud_json(answer "${answer}")
      _mud_json_bool(found "${found}")
      set(items "")
      foreach(target IN LISTS targets)
        _mud_json(target "${target}")
        list(APPEND items "${target}")
      endforeach()
      list(JOIN items "," items)
      string(APPEND text "${separator}{${head},\"answer\":${answer},\"found\":${found},\"targets\":[${items}]}")
      set(separator ",\n")
    endforeach()
  endif()
  file(WRITE "${log}" "${text}\n]\n")
endfunction()

# Starts the record of one lookup, with `answer` and not found until _mud_finish says otherwise:
# a lookup that stops the configure is logged as it stood. Also starts the frame that collects
# the imported targets the lookup creates in this directory. Any further arguments are the
# components the lookup requires.
function(_mud_begin kind name answer required quiet mode version url from)
  get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  math(EXPR count "${index} + 1")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_COUNT ${count})
  foreach(field kind name mode version url from)
    _mud_json(${field} "${${field}}")
  endforeach()
  _mud_json_bool(required "${required}")
  _mud_json_bool(quiet "${quiet}")
  set(components "")
  foreach(component IN LISTS ARGN)
    _mud_json(component "${component}")
    list(APPEND components "${component}")
  endforeach()
  list(JOIN components "," components)
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_HEAD
    "\"kind\":${kind},\"name\":${name},\"required\":${required},\"quiet\":${quiet},\"mode\":${mode},\"version\":${version},\"components\":[${components}],\"url\":${url},\"from\":${from}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER "${answer}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_FOUND FALSE)
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_TARGETS "")

  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  get_directory_property(before IMPORTED_TARGETS)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD ${index})
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_BEFORE "${before}")
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_CHILDREN "")
  math(EXPR depth "${depth} + 1")
  set_property(GLOBAL PROPERTY _MUD_DEPTH ${depth})
  _mud_write_log()
endfunction()

# Ends the innermost frame and its record. `out` receives the imported targets the lookup
# created, without those of the lookups nested in it, so that each target belongs to one record.
function(_mud_finish out answer found)
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  set_property(GLOBAL PROPERTY _MUD_DEPTH ${depth})
  get_property(index GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD)
  get_property(before GLOBAL PROPERTY _MUD_FRAME_${depth}_BEFORE)
  get_property(children GLOBAL PROPERTY _MUD_FRAME_${depth}_CHILDREN)
  get_directory_property(created IMPORTED_TARGETS)
  if(before)
    list(REMOVE_ITEM created ${before})
  endif()
  set(own "${created}")
  if(children)
    list(REMOVE_ITEM own ${children})
  endif()
  if(depth GREATER 0)
    math(EXPR parent "${depth} - 1")
    set_property(GLOBAL APPEND PROPERTY _MUD_FRAME_${parent}_CHILDREN ${created})
  endif()
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER "${answer}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_FOUND "${found}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_TARGETS "${own}")
  _mud_write_log()
  set(${out} "${own}" PARENT_SCOPE)
endfunction()

# --- Answers ----------------------------------------------------------------------------------

# The "not found" answer: a config file in the redirects folder that sets <Name>_FOUND to FALSE,
# with a version file that accepts any version. CMake reads that folder before anything else in
# every mode, and such a file ends the lookup. One pair per name the call may look for.
function(_mud_write_stubs name message)
  _mud_keyword_values(names NAMES ${ARGN})
  _mud_keyword_values(configs CONFIGS ${ARGN})
  set(files "")
  if(configs)
    foreach(config IN LISTS configs)
      string(REGEX REPLACE "\\.cmake$" "" base "${config}")
      list(APPEND files "${config}" "${base}-version.cmake" "${base}Version.cmake")
    endforeach()
  else()
    foreach(n IN LISTS name names)
      list(APPEND files "${n}Config.cmake" "${n}ConfigVersion.cmake")
    endforeach()
  endif()
  set(config_text "set(${name}_FOUND FALSE)\nset(${name}_NOT_FOUND_MESSAGE [==[${message}]==])\n")
  set(version_text "set(PACKAGE_VERSION \"\${PACKAGE_FIND_VERSION}\")\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\nset(PACKAGE_VERSION_EXACT TRUE)\n")
  foreach(file IN LISTS files)
    if(file MATCHES "[Vv]ersion\\.cmake$")
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${file}" "${version_text}")
    else()
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${file}" "${config_text}")
    endif()
  endforeach()
endfunction()

# Loads the packages store entry `pkg` was built against, dependencies first, once per
# directory: installed config files of static libraries name their dependencies' targets
# without looking them up. ARGN is added to each lookup (GLOBAL).
function(_mud_load_closure pkg)
  foreach(dep IN LISTS MUD_PKG_${pkg}_BUILT_AGAINST)
    string(TOLOWER "${dep}" lower)
    get_property(done DIRECTORY PROPERTY "_MUD_LOADED_${lower}")
    if(NOT done)
      set_property(DIRECTORY PROPERTY "_MUD_LOADED_${lower}" TRUE)
      set(_mud_from_hook TRUE)
      find_package(${dep} QUIET ${ARGN})
    endif()
  endforeach()
endfunction()

# Points CMake's own search for `name` at known name `k`: the entry's find-variables,
# <Name>_ROOT and, with a usable config file, <Name>_DIR. `scope` is empty or PARENT_SCOPE.
# A stub left by an earlier refusal of this name in this configure is removed.
macro(_mud_point_at_store name k scope)
  list(GET MUD_NAME_PKG ${k} _mud_p)
  foreach(_mud_v IN LISTS MUD_PKG_${_mud_p}_VARIABLES)
    set(${MUD_PKG_${_mud_p}_VARIABLE_${_mud_v}_NAME} "${MUD_PKG_${_mud_p}_VARIABLE_${_mud_v}_VALUE}" ${scope})
  endforeach()
  set(${name}_ROOT "${MUD_PKG_${_mud_p}_PREFIX}" ${scope})
  if(NOT "${MUD_NAME_${k}_DIR}" STREQUAL "")
    set(${name}_DIR "${MUD_NAME_${k}_DIR}" ${scope})
  endif()
  file(REMOVE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${name}Config.cmake"
              "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${name}ConfigVersion.cmake")
endmacro()

# The arguments of the lookup that answers `name` from known name `k`: the original ones,
# Module mode for a Module-only name, and kept to the store: HINTS and PATHS are dropped, and a
# search for config files skips every place outside CMAKE_PREFIX_PATH and <Name>_ROOT.
function(_mud_store_args out name k)
  get_property(keywords GLOBAL PROPERTY _MUD_FIND_KEYWORDS)
  set(args "")
  set(skip FALSE)
  foreach(arg IN LISTS ARGN)
    if(arg STREQUAL "HINTS" OR arg STREQUAL "PATHS")
      set(skip TRUE)
      continue()
    elseif(arg IN_LIST keywords)
      set(skip FALSE)
    endif()
    if(NOT skip)
      list(APPEND args "${arg}")
    endif()
  endforeach()
  if(MUD_NAME_${k}_MODULE_ONLY)
    list(REMOVE_ITEM args CONFIG NO_MODULE)
    if(NOT "MODULE" IN_LIST args)
      list(APPEND args MODULE)
    endif()
  endif()
  _mud_searches_config_only(config_only "${name}" ${args})
  if(config_only)
    list(APPEND args NO_CMAKE_ENVIRONMENT_PATH NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY
      NO_CMAKE_SYSTEM_PATH NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
  endif()
  set(${out} "${args}" PARENT_SCOPE)
endfunction()

# The first half of find_package(<name> ARGN): decides the answer, logs the lookup and, when CMake
# is to search, sets in the caller's scope what the search needs. Sets `_mud_answer` and, for
# every answer but "not-found", `_mud_args`, the arguments of the search.
function(_mud_find_begin name)
  set(from "${CMAKE_CURRENT_LIST_FILE}")
  if(_mud_from_hook)
    set(from "${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
    set(_mud_from_hook "" PARENT_SCOPE)
  endif()
  set(required FALSE)
  if("REQUIRED" IN_LIST ARGN)
    set(required TRUE)
  endif()
  set(quiet FALSE)
  if("QUIET" IN_LIST ARGN)
    set(quiet TRUE)
  endif()
  _mud_mode(mode ${ARGN})
  set(version "")
  if(ARGC GREATER 1 AND ARGV1 MATCHES "^[0-9]")
    set(version "${ARGV1}")
  endif()
  # Required components: those after COMPONENTS, and those after REQUIRED.
  _mud_keyword_values(components COMPONENTS ${ARGN})
  _mud_keyword_values(required_components REQUIRED ${ARGN})
  list(APPEND components ${required_components})

  string(TOLOWER "${name}" lower)
  list(FIND MUD_NAMES_LOWER "${lower}" k)
  if(k GREATER -1)
    set(answer "store")
  elseif(name IN_LIST MUD_SYSTEM_ALLOWLIST)
    set(answer "system")
  elseif(name IN_LIST MUD_TOOL_ALLOWLIST)
    set(answer "tool")
  else()
    set(answer "not-found")
  endif()

  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  if(answer STREQUAL "store")
    # Until the search says otherwise: a REQUIRED search the store's copy fails stops the
    # configure inside it.
    _mud_begin(find_package "${name}" store-rejected ${required} ${quiet} "${mode}" "${version}" "" "${from}" ${components})
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_KNOWN ${k})
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS "${ARGN}")
    list(GET MUD_NAME_PKG ${k} pkg)
    _mud_load_closure(${pkg})
    _mud_point_at_store("${name}" ${k} PARENT_SCOPE)
    _mud_store_args(args "${name}" ${k} ${ARGN})
  elseif(answer STREQUAL "not-found")
    _mud_begin(find_package "${name}" not-found ${required} ${quiet} "${mode}" "${version}" "" "${from}" ${components})
    _mud_write_stubs("${name}" "mud: package ${name} is not a dependency of this build" ${ARGN})
    _mud_finish(targets not-found FALSE)
    set(args "")
  else()
    _mud_begin(find_package "${name}" ${answer} ${required} ${quiet} "${mode}" "${version}" "" "${from}" ${components})
    set(args "${ARGN}")
  endif()
  set(_mud_answer "${answer}" PARENT_SCOPE)
  set(_mud_args "${args}" PARENT_SCOPE)
endfunction()

# The second half, after CMake's own search: what the library saw, and "not found" for a store
# name the store's copy did not satisfy, so that CMake's search does not go on to the machine.
function(_mud_find_end name)
  string(TOUPPER "${name}" upper)
  set(found FALSE)
  if(${name}_FOUND OR ${upper}_FOUND)
    set(found TRUE)
  endif()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  get_property(index GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD)
  get_property(answer GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER)
  if(answer STREQUAL "store-rejected")
    get_property(k GLOBAL PROPERTY _MUD_FRAME_${depth}_KNOWN)
    if(found)
      set(answer "store")
      if(NOT ${name}_FOUND)
        # Set by a Find module that sets only <NAME>_FOUND: CMake checks <Name>_FOUND.
        set(${name}_FOUND TRUE PARENT_SCOPE)
      endif()
    else()
      get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
      list(GET MUD_NAME_PKG ${k} pkg)
      list(JOIN args " " call)
      _mud_write_stubs("${name}"
        "mud: the store's copy of ${MUD_PKG_${pkg}_NAME} does not satisfy find_package(${name} ${call})"
        ${args})
    endif()
  endif()
  _mud_finish(targets "${answer}" ${found})
  if(answer STREQUAL "store")
    set_property(DIRECTORY APPEND PROPERTY _MUD_STORE_TARGETS ${targets})
  endif()
endfunction()

# --- FetchContent -----------------------------------------------------------------------------

# The key a URL is compared by (index.md, "URL normalisation").
function(_mud_normalize_url out url)
  string(TOLOWER "${url}" u)
  if(u MATCHES "^file:")
    string(REGEX REPLACE "^file://" "" u "${u}")
    string(REGEX REPLACE "^file:" "" u "${u}")
    string(REGEX REPLACE "/$" "" u "${u}")
    string(REGEX REPLACE "\\.git$" "" u "${u}")
    set(${out} "file:${u}" PARENT_SCOPE)
    return()
  endif()
  string(REGEX REPLACE "^[a-z][a-z0-9+.-]*://" "" u "${u}")
  string(REGEX REPLACE "^[^/]*@" "" u "${u}")
  string(REGEX REPLACE "^([^/:]*):[0-9]+(/|$)" "\\1\\2" u "${u}")
  string(REGEX REPLACE "^([^/:]*):" "\\1/" u "${u}")
  if(u MATCHES "^([^/]*/[^/]*/[^/]*)")
    set(u "${CMAKE_MATCH_1}")
  endif()
  string(REGEX REPLACE "\\.git$" "" u "${u}")
  set(${out} "${u}" PARENT_SCOPE)
endfunction()

# The value after `keyword` in the declared details, or empty.
function(_mud_detail out keyword)
  set(value "")
  list(FIND ARGN "${keyword}" i)
  if(i GREATER -1)
    math(EXPR i "${i} + 1")
    list(LENGTH ARGN n)
    if(i LESS n)
      list(GET ARGN ${i} value)
    endif()
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# FetchContent_MakeAvailable(<name>), with the details of its FetchContent_Declare as ARGN.
function(_mud_fetchcontent name)
  _mud_detail(url GIT_REPOSITORY ${ARGN})
  if(url STREQUAL "")
    _mud_detail(url URL ${ARGN})
  endif()
  # By URL. By name only when no URL was declared: a URL that matches nothing means a different
  # project, whatever its name.
  set(pkg -1)
  if(NOT url STREQUAL "")
    _mud_normalize_url(key "${url}")
    list(FIND MUD_URL_KEYS "${key}" i)
    if(i GREATER -1)
      list(GET MUD_URL_PKGS ${i} pkg)
    endif()
  else()
    string(TOLOWER "${name}" lower)
    list(FIND MUD_NAMES_LOWER "${lower}" k)
    if(k GREATER -1)
      list(GET MUD_NAME_PKG ${k} pkg)
    else()
      list(FIND MUD_PACKAGES "${lower}" pkg)
    endif()
  endif()

  if(pkg EQUAL -1)
    _mud_begin(FetchContent "${name}" not-found TRUE FALSE "" "" "${url}" "${CMAKE_CURRENT_LIST_FILE}")
    _mud_finish(targets not-found FALSE)
    message(FATAL_ERROR "mud: FetchContent request ${name} (${url}) is not a dependency of this build")
  endif()

  # FetchContent targets are visible everywhere; imported targets only where they were found.
  set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL TRUE)
  _mud_begin(FetchContent "${name}" store TRUE FALSE "" "" "${url}" "${CMAKE_CURRENT_LIST_FILE}")
  _mud_load_closure(${pkg} GLOBAL)
  # Config mode first where there is a config file: the library's own target names exist only
  # there (PNG::png_static, freetype). Then the default lookup, for a Find module's names.
  set(found FALSE)
  foreach(find IN LISTS MUD_PKG_${pkg}_NAMES)
    string(TOLOWER "${find}" lower)
    list(FIND MUD_NAMES_LOWER "${lower}" k)
    _mud_point_at_store("${find}" ${k} "")
    set(config_found FALSE)
    if(NOT MUD_NAME_${k}_MODULE_ONLY AND NOT "${MUD_NAME_${k}_DIR}" STREQUAL "")
      find_package(${find} CONFIG QUIET GLOBAL BYPASS_PROVIDER NO_CMAKE_ENVIRONMENT_PATH
        NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY NO_CMAKE_SYSTEM_PATH
        NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
      set(config_found ${${find}_FOUND})
    endif()
    _mud_has_find_module(has_module "${find}")
    if(MUD_NAME_${k}_MODULE_ONLY)
      find_package(${find} MODULE QUIET GLOBAL BYPASS_PROVIDER)
    elseif(has_module)
      find_package(${find} QUIET GLOBAL BYPASS_PROVIDER)
    elseif(NOT config_found)
      find_package(${find} QUIET GLOBAL BYPASS_PROVIDER NO_CMAKE_ENVIRONMENT_PATH
        NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY NO_CMAKE_SYSTEM_PATH
        NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
    endif()
    string(TOUPPER "${find}" upper)
    if(${find}_FOUND OR ${upper}_FOUND)
      set(found TRUE)
    endif()
  endforeach()
  _mud_finish(targets store ${found})
  set_property(DIRECTORY APPEND PROPERTY _MUD_STORE_TARGETS ${targets})

  # Targets an earlier find_package in this directory loaded without GLOBAL.
  get_property(store_targets DIRECTORY PROPERTY _MUD_STORE_TARGETS)
  foreach(target IN LISTS store_targets)
    if(TARGET ${target})
      get_target_property(global ${target} IMPORTED_GLOBAL)
      if(NOT global)
        set_property(TARGET ${target} PROPERTY IMPORTED_GLOBAL TRUE)
      endif()
    endif()
  endforeach()

  # A subdirectory build defines both `x` and `ns::x`, an installed package only `ns::x`.
  foreach(target IN LISTS targets)
    if(target MATCHES "::([^:]+)$" AND NOT TARGET ${CMAKE_MATCH_1})
      set(short "${CMAKE_MATCH_1}")
      get_target_property(type ${target} TYPE)
      if(type STREQUAL "EXECUTABLE")
        add_executable(${short} ALIAS ${target})
      else()
        add_library(${short} ALIAS ${target})
      endif()
    endif()
  endforeach()
  foreach(i IN LISTS MUD_PKG_${pkg}_ALIASES)
    set(alias "${MUD_PKG_${pkg}_ALIAS_${i}_NAME}")
    set(target "${MUD_PKG_${pkg}_ALIAS_${i}_TARGET}")
    if(NOT TARGET ${alias} AND TARGET ${target})
      get_target_property(type ${target} TYPE)
      if(type STREQUAL "EXECUTABLE")
        add_executable(${alias} ALIAS ${target})
      else()
        add_library(${alias} ALIAS ${target})
      endif()
    endif()
  endforeach()

  # ${<name>_SOURCE_DIR} still leads to the library's files.
  FetchContent_SetPopulated(${name} SOURCE_DIR "${MUD_PKG_${pkg}_SOURCE}")
endfunction()

# --- The provider -----------------------------------------------------------------------------

# A macro, because find_package results are variables in the caller's scope. Nested lookups
# re-enter it and overwrite its variables: `_mud_args` is read before CMake's search starts, and
# nothing after the search reads a variable set before it.
macro(_mud_provide_dependency method dep_name)
  if("${method}" STREQUAL "FIND_PACKAGE")
    _mud_find_begin("${dep_name}" ${ARGN})
    if(NOT _mud_answer STREQUAL "not-found")
      find_package(${dep_name} ${_mud_args} BYPASS_PROVIDER)
      _mud_find_end("${dep_name}")
    endif()
  else()
    _mud_fetchcontent("${dep_name}" ${ARGN})
  endif()
endmacro()

cmake_language(SET_DEPENDENCY_PROVIDER _mud_provide_dependency
  SUPPORTED_METHODS FIND_PACKAGE FETCHCONTENT_MAKEAVAILABLE_SERIAL)

cmake_policy(POP)
