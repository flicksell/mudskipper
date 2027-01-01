# mud-hook.cmake: the dependency provider of every configure mud runs, passed through
# CMAKE_PROJECT_TOP_LEVEL_INCLUDES. It answers each find_package and FetchContent_MakeAvailable
# from mud's store or by an explicit decision, never from whatever is installed on the machine.
# Rules: docs/contracts/interception.md.
#
# Reads  ${MUD_HOOK_DIR}/state.cmake    what this configure may be answered from (intercept.cpp)
# Writes ${MUD_HOOK_DIR}/requests.jsonl every lookup: a line when it starts and one when it ends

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
set_property(GLOBAL PROPERTY _MUD_LOG "${MUD_HOOK_DIR}/requests.jsonl")
set_property(GLOBAL PROPERTY _MUD_REQUEST_COUNT 0)
set_property(GLOBAL PROPERTY _MUD_DEPTH 0)
set_property(GLOBAL PROPERTY _MUD_CONFINED 0)
set_property(GLOBAL PROPERTY _MUD_MACHINE_DEPTH 0)
file(WRITE "${MUD_HOOK_DIR}/requests.jsonl" "")

# The top-level directory of this configure and its build folder, as CMake keeps them.
# CMAKE_SOURCE_DIR and CMAKE_BINARY_DIR are variables a project can give another value, and i2pd
# does, before project(): its CMakeLists.txt is in build/, and it means the folder above.
get_property(_mud_dir DIRECTORY PROPERTY SOURCE_DIR)
while(NOT _mud_dir STREQUAL "")
  set_property(GLOBAL PROPERTY _MUD_TOP_SOURCE "${_mud_dir}")
  get_property(_mud_dir DIRECTORY "${_mud_dir}" PROPERTY PARENT_DIRECTORY)
endwhile()
get_property(_mud_dir GLOBAL PROPERTY _MUD_TOP_SOURCE)
get_property(_mud_dir DIRECTORY "${_mud_dir}" PROPERTY BINARY_DIR)
set_property(GLOBAL PROPERTY _MUD_TOP_BINARY "${_mud_dir}")
unset(_mud_dir)

# Runs `command` at the end of the top-level directory, when all of the project's files were read.
function(_mud_at_end command)
  get_property(top GLOBAL PROPERTY _MUD_TOP_SOURCE)
  cmake_language(EVAL CODE "cmake_language(DEFER DIRECTORY [==[${top}]==] CALL ${command} ${ARGN})")
endfunction()

# Every directory of this configure so far, the top-level one first.
function(_mud_directories out)
  get_property(queue GLOBAL PROPERTY _MUD_TOP_SOURCE)
  set(all "")
  while(queue)
    list(POP_FRONT queue dir)
    list(APPEND all "${dir}")
    get_property(subdirectories DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
    list(APPEND queue ${subdirectories})
  endwhile()
  set(${out} "${all}" PARENT_SCOPE)
endfunction()

# The project's own trees: its top-level directory and build folder, and what it calls so when it
# gave CMAKE_SOURCE_DIR or CMAKE_BINARY_DIR another value (i2pd's modules are in the folder above
# its CMakeLists.txt). `kinds` is SOURCE, or SOURCE and BINARY.
function(_mud_own_trees out kinds)
  set(trees "")
  foreach(kind IN LISTS kinds)
    get_property(top GLOBAL PROPERTY _MUD_TOP_${kind})
    list(APPEND trees "${top}" ${CMAKE_${kind}_DIR})
  endforeach()
  list(REMOVE_DUPLICATES trees)
  set(${out} "${trees}" PARENT_SCOPE)
endfunction()

# --- Names -------------------------------------------------------------------------------------

# Names reach file names, generated files and commands, so only these characters are let through.
function(_mud_check_name value what)
  if(NOT value MATCHES "^[A-Za-z0-9_.+-]+$")
    message(FATAL_ERROR "mud: refusing ${what} \"${value}\": a name may contain only letters, "
      "digits, '_', '.', '+' and '-'")
  endif()
endfunction()

function(_mud_check_target value what)
  if(NOT value MATCHES "^[A-Za-z0-9_.+-]+(::[A-Za-z0-9_.+-]+)*$")
    message(FATAL_ERROR "mud: refusing ${what} \"${value}\": a target name may contain only "
      "letters, digits, '_', '.', '+', '-' and '::'")
  endif()
endfunction()

# A find-variable is set in the caller's scope before a lookup, so it may name neither one of the
# hook's own variables nor one that widens or moves CMake's search.
function(_mud_check_variable value)
  _mud_check_name("${value}" "find-variable")
  string(TOUPPER "${value}" upper)
  if(upper MATCHES "^_?MUD_" OR value MATCHES "^CMAKE_(IGNORE_|FIND_|SYSTEM_|PROJECT_)"
      OR value MATCHES "^CMAKE_(PREFIX_PATH|MODULE_PATH|TOOLCHAIN_FILE)$")
    message(FATAL_ERROR "mud: refusing find-variable \"${value}\": it would change the "
      "dependency hook or CMake's search restrictions")
  endif()
endfunction()

foreach(_mud_name IN LISTS MUD_SYSTEM_ALLOWLIST MUD_TOOL_ALLOWLIST)
  _mud_check_name("${_mud_name}" "allowlisted name")
endforeach()
# mud answered these lookups "not found" before project(), where the hook was not loaded yet, with
# CMAKE_DISABLE_FIND_PACKAGE_<Name> in the cache. From here on the hook answers them, so that
# variable is switched off for the rest of the configure: this is the top-level directory's scope.
foreach(_mud_name IN LISTS MUD_NOT_FOUND_BEFORE_PROJECT)
  _mud_check_name("${_mud_name}" "CMake package name")
  set(CMAKE_DISABLE_FIND_PACKAGE_${_mud_name} FALSE)
endforeach()
foreach(_mud_name IN LISTS MUD_MACHINE)
  if(NOT _mud_name MATCHES "^([A-Za-z0-9_.+-]*)[*]?$")
    message(FATAL_ERROR "mud: refusing from-machine name \"${_mud_name}\"")
  endif()
endforeach()
foreach(_mud_name IN LISTS MUD_MACHINE_VARIABLES)
  if(NOT _mud_name MATCHES "^[A-Za-z0-9_]*[*]?$")
    message(FATAL_ERROR "mud: refusing variables-from-machine name \"${_mud_name}\"")
  endif()
endforeach()
foreach(_mud_name IN LISTS MUD_MACHINE_ENV)
  if(NOT _mud_name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
    message(FATAL_ERROR "mud: refusing environment variable \"${_mud_name}\"")
  endif()
endforeach()
list(LENGTH MUD_PACKAGES _mud_count)
math(EXPR _mud_count "${_mud_count} - 1")
if(_mud_count GREATER_EQUAL 0)
  foreach(_mud_p RANGE ${_mud_count})
    foreach(_mud_name IN LISTS MUD_PKG_${_mud_p}_NAMES MUD_PKG_${_mud_p}_BUILT_AGAINST
        MUD_PKG_${_mud_p}_OWN_LOOKUPS)
      _mud_check_name("${_mud_name}" "CMake package name")
    endforeach()
    foreach(_mud_name IN LISTS MUD_PKG_${_mud_p}_NAMES)
      string(TOLOWER "${_mud_name}" _mud_i)
      list(FIND MUD_NAMES_LOWER "${_mud_i}" _mud_i)
      foreach(_mud_c IN LISTS MUD_NAME_${_mud_i}_COMPONENTS)
        _mud_check_name("${_mud_c}" "component")
      endforeach()
    endforeach()
    foreach(_mud_name IN LISTS MUD_PKG_${_mud_p}_LINK)
      _mud_check_target("${_mud_name}" "linked target")
    endforeach()
    foreach(_mud_i IN LISTS MUD_PKG_${_mud_p}_ALIASES)
      _mud_check_target("${MUD_PKG_${_mud_p}_ALIAS_${_mud_i}_NAME}" "alias")
      _mud_check_target("${MUD_PKG_${_mud_p}_ALIAS_${_mud_i}_TARGET}" "alias target")
    endforeach()
    foreach(_mud_i IN LISTS MUD_PKG_${_mud_p}_VARIABLES)
      _mud_check_variable("${MUD_PKG_${_mud_p}_VARIABLE_${_mud_i}_NAME}")
    endforeach()
  endforeach()
endif()

# --- Libraries linked by name -------------------------------------------------------------------

# A library linked by its name alone (`-lz`, `target_link_libraries(x z)`, the names in
# ${ZLIB_LIBRARIES} of a pkg_check_modules) is the linker's to find, and a Unix linker ends in the
# machine's own folders. The lib folders of this configure's packages come before those: for every
# target made after this, as a link option, which no CMAKE_EXE_LINKER_FLAGS of the library's
# replaces, and in the flags CMake starts from, which a try_compile takes (check_library_exists).
# An open configure has the flags of mud-targets.cmake instead (wrapped.md).
if(_mud_count GREATER_EQUAL 0 AND NOT MUD_OPEN AND NOT CMAKE_HOST_WIN32)
  foreach(_mud_p RANGE ${_mud_count})
    foreach(_mud_name IN ITEMS lib lib64)
      set(_mud_i "${MUD_PKG_${_mud_p}_PREFIX}/${_mud_name}")
      if(NOT "${MUD_PKG_${_mud_p}_PREFIX}" STREQUAL "" AND IS_DIRECTORY "${_mud_i}")
        add_link_options("-L${_mud_i}")
        if(_mud_i MATCHES " ")
          set(_mud_i "\"${_mud_i}\"") # the flags are a command line
        endif()
        string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -L${_mud_i}")
      endif()
    endforeach()
  endforeach()
endif()

# --- Shared libraries ---------------------------------------------------------------------------

# A program finds a shared library of the store by its run path. CMake writes one for a library it
# knows a target links; not for one linked by its name, or loaded while the program runs. So each
# target gets the folders of all of them, once every target is made, whatever the project set
# before. What a dependency installs keeps them: on Linux the run path of a program does not reach
# what its libraries load. (Windows has no run path: mud puts the DLLs beside the programs.)
if(NOT "${MUD_RUN_PATHS}" STREQUAL "" AND NOT WIN32)
  function(_mud_set_run_paths)
    get_property(paths GLOBAL PROPERTY _MUD_STATE_MUD_RUN_PATHS)
    get_property(project GLOBAL PROPERTY _MUD_STATE_MUD_PROJECT)
    _mud_directories(directories)
    foreach(dir IN LISTS directories)
      get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
      foreach(target IN LISTS targets)
        set_property(TARGET "${target}" APPEND PROPERTY BUILD_RPATH ${paths})
        set_property(TARGET "${target}" PROPERTY SKIP_BUILD_RPATH FALSE)
        get_property(as_installed TARGET "${target}" PROPERTY BUILD_WITH_INSTALL_RPATH)
        if(as_installed OR NOT project)
          set_property(TARGET "${target}" APPEND PROPERTY INSTALL_RPATH ${paths})
        endif()
      endforeach()
    endforeach()
  endfunction()
  _mud_at_end(_mud_set_run_paths)
endif()

# --- The MSVC runtime library -------------------------------------------------------------------

# A dependency is built for the runtime library the project links, which mud's toolchain file sets
# (toolchain.md, "MSVC runtime library"). A library may set the variable again to a choice of its
# own that knows nothing of it (abseil: the DLL one, unless an option of its own is on), so each
# target gets the runtime once all of them are made. So too the debug information that the
# toolchain file chose ("User-facing profiles"), where it chose any.
if(NOT MUD_PROJECT AND NOT "${CMAKE_MSVC_RUNTIME_LIBRARY}" STREQUAL "")
  set_property(GLOBAL PROPERTY _MUD_MSVC_RUNTIME "${CMAKE_MSVC_RUNTIME_LIBRARY}")
  if(DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT)
    set_property(GLOBAL PROPERTY _MUD_MSVC_DEBUG "${CMAKE_MSVC_DEBUG_INFORMATION_FORMAT}")
  endif()
  function(_mud_set_msvc_runtime)
    get_property(runtime GLOBAL PROPERTY _MUD_MSVC_RUNTIME)
    get_property(debug_set GLOBAL PROPERTY _MUD_MSVC_DEBUG SET)
    get_property(debug GLOBAL PROPERTY _MUD_MSVC_DEBUG)
    _mud_directories(directories)
    foreach(dir IN LISTS directories)
      get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
      if(targets)
        set_property(TARGET ${targets} PROPERTY MSVC_RUNTIME_LIBRARY "${runtime}")
        if(debug_set)
          set_property(TARGET ${targets} PROPERTY MSVC_DEBUG_INFORMATION_FORMAT "${debug}")
        endif()
      endif()
    endforeach()
  endfunction()
  _mud_at_end(_mud_set_msvc_runtime)
endif()

# --- The optimisation of a Debug build ---------------------------------------------------------

# With the MSVC runtime a dependency of a debug build has the build type Debug for its runtime's
# sake, and the toolchain file's flags in place of CMake's, which optimise it (toolchain.md,
# "User-facing profiles"). A library that writes /Od to its flags for that build type (assimp,
# libgit2) means a build that is debugged, and /RTC1 beside /O2 stops the compiler. So what turns
# the optimisation off is taken out each time a library sets the variable, in whichever directory.
if(NOT MUD_PROJECT AND CMAKE_BUILD_TYPE STREQUAL "Debug"
   AND DEFINED CMAKE_MSVC_DEBUG_INFORMATION_FORMAT AND CMAKE_MSVC_DEBUG_INFORMATION_FORMAT STREQUAL "")
  set_property(GLOBAL PROPERTY _MUD_DEBUG_FLAGS "${CMAKE_CXX_FLAGS_DEBUG}")
  # A macro, so that it sets the variable where the library did. variable_watch does not call it for
  # what it sets itself.
  macro(_mud_keep_optimised variable access)
    if("${access}" STREQUAL "MODIFIED_ACCESS")
      string(REGEX REPLACE "(^| +)[-/](Od|O0|Ob[01]|RTC[1csu]+)" "" _mud_flags "${${variable}}")
      if(NOT _mud_flags MATCHES "(^| )[-/]O[123xst]")
        get_property(_mud_own_flags GLOBAL PROPERTY _MUD_DEBUG_FLAGS)
        string(PREPEND _mud_flags "${_mud_own_flags} ")
      endif()
      set(${variable} "${_mud_flags}")
    endif()
  endmacro()
  foreach(_mud_language IN ITEMS C CXX)
    variable_watch(CMAKE_${_mud_language}_FLAGS_DEBUG _mud_keep_optimised)
  endforeach()
  unset(_mud_language)
  # Under policy CMP0184 (SDL) CMake adds /RTC1 itself, to the targets it makes for `import std` too,
  # which have no properties of a library's. It adds none to any target when its default is empty.
  macro(_mud_no_runtime_checks variable access)
    if("${access}" STREQUAL "MODIFIED_ACCESS")
      set(${variable} "")
    endif()
  endmacro()
  variable_watch(CMAKE_MSVC_RUNTIME_CHECKS_DEFAULT _mud_no_runtime_checks)
endif()

# --- Find modules included by name -------------------------------------------------------------

# include(Find<Name>) loads a Find module without find_package, so the provider never sees it:
# harfbuzz loads FreeType so. The module path is the one place to stand in front of it: CMake
# reads its own modules only after every folder of CMAKE_MODULE_PATH. A folder of the hook's,
# appended to CMAKE_MODULE_PATH, holds a Find<Name>.cmake for every Find module CMake
# ships and every CMake package name of this configure's packages, which answers as
# find_package(<Name>) would (_mud_included_find). The helpers CMake ships under such names are
# not Find modules. Nor are the modules a policy removes (CMP0146, CMP0148, CMP0167): under the
# policies of a search CMake skips its own and looks for a config file, which a module standing
# in front of it would prevent (i2pd's Boost), and an include() of one reads CMake's own, which
# under the includer's policies looks the package up through the provider or the pinned Python.
# Every file is the same, so a stale one does no harm; those of names no longer wanted are
# removed all the same.
set(_mud_dir "${MUD_HOOK_DIR}/modules")
# Not made in the project's own configure, whose path the folder is not on.
if(NOT MUD_PROJECT)
  set(_mud_not_modules
    "^Find(PackageHandleStandardArgs|PackageMessage|osg_functions|Boost|CUDA|PythonInterp|PythonLibs)[.]cmake$")
  file(GLOB _mud_files LIST_DIRECTORIES false "${CMAKE_ROOT}/Modules/Find*.cmake")
  set(_mud_wanted "")
  foreach(_mud_file IN LISTS _mud_files)
    get_filename_component(_mud_file "${_mud_file}" NAME)
    if(NOT _mud_file MATCHES "${_mud_not_modules}")
      list(APPEND _mud_wanted "${_mud_file}")
    endif()
  endforeach()
  if(_mud_count GREATER_EQUAL 0)
    foreach(_mud_p RANGE ${_mud_count})
      foreach(_mud_name IN LISTS MUD_PKG_${_mud_p}_NAMES)
        if(NOT "Find${_mud_name}.cmake" MATCHES "${_mud_not_modules}")
          list(APPEND _mud_wanted "Find${_mud_name}.cmake")
        endif()
      endforeach()
    endforeach()
  endif()
  file(GLOB _mud_files LIST_DIRECTORIES false "${_mud_dir}/*")
  foreach(_mud_file IN LISTS _mud_files)
    get_filename_component(_mud_name "${_mud_file}" NAME)
    if(NOT _mud_name IN_LIST _mud_wanted)
      file(REMOVE "${_mud_file}")
    endif()
  endforeach()
  string(CONCAT _mud_text
    "# Written by mud's dependency hook: include(Find<Name>) is answered as find_package(<Name>).\n"
    "# Nothing is read after the include or the lookup, which may run this file again here.\n"
    "_mud_included_find(_mud_included_real _mud_included_args)\n"
    "if(NOT _mud_included_real STREQUAL \"\")\n"
    "  include(\"\${_mud_included_real}\")\n"
    "elseif(DEFINED _mud_included_args)\n"
    "  find_package(\${_mud_included_args})\n"
    "endif()\n"
    "unset(_mud_included_real)\n"
    "unset(_mud_included_args)\n"
    "unset(_mud_included_from)\n")
  foreach(_mud_file IN LISTS _mud_wanted)
    set(_mud_old "")
    if(EXISTS "${_mud_dir}/${_mud_file}")
      file(READ "${_mud_dir}/${_mud_file}" _mud_old)
    endif()
    if(NOT _mud_old STREQUAL _mud_text)
      file(WRITE "${_mud_dir}/${_mud_file}" "${_mud_text}")
    endif()
  endforeach()
endif()
# In a dependency's configure only, and appended there, not put first. The project's own
# CMake reads the variable as it set it: stlink includes `${CMAKE_MODULE_PATH}/get_version.cmake`,
# and ioquake3 hands the list on in one argument (`-DCMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}` in
# ExternalProject's CMAKE_ARGS, which splits at `;`); a dependency that does the same keeps its
# own folder first, where a sub-build takes it.
if(NOT MUD_PROJECT)
  list(APPEND CMAKE_MODULE_PATH "${_mud_dir}")
  # FindPkgConfig puts the folders of CMAKE_PREFIX_PATH before those mud gives pkg-config, which
  # hold every .pc file of the store the library may see. A library that adds a folder of the
  # machine to that path (libwebsockets adds Homebrew's) would be answered with the machine's.
  set(PKG_CONFIG_USE_CMAKE_PREFIX_PATH FALSE)
  # A library that looks pkg-config up itself gets mud's, too, which PKG_CONFIG names and PATH has
  # first: the folder holds nothing else (interception.md, "What the hook cannot see").
  get_filename_component(_mud_text "${CMAKE_CURRENT_LIST_DIR}/../pkgconfig/bin" ABSOLUTE)
  if(EXISTS "${_mud_text}/pkg-config")
    list(PREPEND CMAKE_PROGRAM_PATH "${_mud_text}")
  endif()
endif()
set_property(GLOBAL PROPERTY _MUD_MODULES "${_mud_dir}")
set_property(GLOBAL PROPERTY _MUD_SEARCHING "")
unset(_mud_dir)
unset(_mud_not_modules)
unset(_mud_files)
unset(_mud_file)
unset(_mud_wanted)
unset(_mud_text)
unset(_mud_old)

# A toolchain file for another system may let CMake look below its roots alone. The store's
# folders are roots too, or no lookup reaches them (toolchain.md, "A toolchain file that names a
# target").
if(_mud_count GREATER_EQUAL 0 AND (CMAKE_FIND_ROOT_PATH OR CMAKE_SYSROOT))
  foreach(_mud_p RANGE ${_mud_count})
    if(NOT "${MUD_PKG_${_mud_p}_PREFIX}" STREQUAL "")
      list(APPEND CMAKE_FIND_ROOT_PATH "${MUD_PKG_${_mud_p}_PREFIX}")
    endif()
  endforeach()
endif()

# A package whose programs this build runs: those of its entry for this machine are found, and not
# those of its entry for the target (toolchain.md, "Programs that run on this machine").
if(_mud_count GREATER_EQUAL 0)
  foreach(_mud_p RANGE ${_mud_count})
    if(NOT "${MUD_PKG_${_mud_p}_HOST_PREFIX}" STREQUAL "")
      foreach(_mud_i bin sbin)
        list(APPEND CMAKE_IGNORE_PATH "${MUD_PKG_${_mud_p}_PREFIX}/${_mud_i}")
        list(APPEND CMAKE_PROGRAM_PATH "${MUD_PKG_${_mud_p}_HOST_PREFIX}/${_mud_i}")
      endforeach()
    endif()
  endforeach()
endif()

# What the hook was told is kept in global properties, out of reach of the library's variables
# and of find-variables, and set again in the scope of each lookup by _mud_state.
file(STRINGS "${MUD_HOOK_DIR}/state.cmake" _mud_lines REGEX "^set\\(MUD_[A-Za-z0-9_]+ ")
set(_mud_names "")
foreach(_mud_line IN LISTS _mud_lines)
  string(REGEX MATCH "^set\\((MUD_[A-Za-z0-9_]+) " _mud_line "${_mud_line}")
  set(_mud_name "${CMAKE_MATCH_1}")
  list(APPEND _mud_names "${_mud_name}")
  set_property(GLOBAL PROPERTY "_MUD_STATE_${_mud_name}" "${${_mud_name}}")
  unset(${_mud_name})
endforeach()
set_property(GLOBAL PROPERTY _MUD_STATE_NAMES "${_mud_names}")
unset(_mud_lines)
unset(_mud_line)
unset(_mud_names)
unset(_mud_name)
unset(_mud_count)
unset(_mud_p)
unset(_mud_i)
unset(_mud_c)

# Sets the hook's state in the scope of the function that calls it, over anything of the same
# name the library or a find-variable set.
macro(_mud_state)
  get_property(_mud_state_names GLOBAL PROPERTY _MUD_STATE_NAMES)
  foreach(_mud_s IN LISTS _mud_state_names)
    get_property(${_mud_s} GLOBAL PROPERTY "_MUD_STATE_${_mud_s}")
  endforeach()
endmacro()

# A CMake quoted argument that holds `value` exactly, for a generated file.
function(_mud_quoted out value)
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(REPLACE "$" "\\$" value "${value}")
  set(${out} "\"${value}\"" PARENT_SCOPE)
endfunction()

# --- Arguments as written ---------------------------------------------------------------------

# The arguments of a lookup travel through the hook as a list of encoded items, so that a value
# holding a backslash, a semicolon, a bracket or a '$', or an empty one, comes out as it went in:
# '%' and those characters become %XX, and the empty string a lone '%'. Keywords, and the names
# the hook accepts, are their own encoding. Every value the hook reads is decoded first.
function(_mud_encode out value)
  if(value STREQUAL "")
    set(${out} "%" PARENT_SCOPE)
    return()
  endif()
  # Most items hold none of them, and every argument of every lookup comes here.
  if(NOT value MATCHES "[][%\\;$]")
    set(${out} "${value}" PARENT_SCOPE)
    return()
  endif()
  string(REPLACE "%" "%25" value "${value}")
  string(REPLACE "\\" "%5C" value "${value}")
  string(REPLACE ";" "%3B" value "${value}")
  string(REPLACE "[" "%5B" value "${value}")
  string(REPLACE "]" "%5D" value "${value}")
  string(REPLACE "$" "%24" value "${value}")
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# Every '%' of an encoded item starts an escape, so each can be replaced on its own, as long as
# %25 comes last.
function(_mud_decode out value)
  if(value STREQUAL "%")
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  if(NOT value MATCHES "%")
    set(${out} "${value}" PARENT_SCOPE)
    return()
  endif()
  string(REPLACE "%5C" "\\" value "${value}")
  string(REPLACE "%3B" ";" value "${value}")
  string(REPLACE "%5B" "[" value "${value}")
  string(REPLACE "%5D" "]" value "${value}")
  string(REPLACE "%24" "$" value "${value}")
  string(REPLACE "%25" "%" value "${value}")
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# The encoded items in ARGN, decoded into a list: for reading them, not for passing them on.
function(_mud_decode_list out)
  set(values "")
  foreach(arg IN LISTS ARGN)
    _mud_decode(arg "${arg}")
    list(APPEND values "${arg}")
  endforeach()
  set(${out} "${values}" PARENT_SCOPE)
endfunction()

# The CMake code that calls `command` with the encoded items in ARGN, each as a bracket argument
# that holds its value exactly: its brackets have more '=' than any ']' in the value is followed
# by, and the newline after the opening bracket is not part of the value.
function(_mud_call_code out command)
  set(code "${command}(")
  foreach(arg IN LISTS ARGN)
    _mud_decode(arg "${arg}")
    set(eq "")
    while(TRUE)
      string(FIND "${arg}" "]${eq}" at)
      if(at EQUAL -1)
        break()
      endif()
      string(APPEND eq "=")
    endwhile()
    string(APPEND code " [${eq}[\n${arg}]${eq}]")
  endforeach()
  set(${out} "${code})" PARENT_SCOPE)
endfunction()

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

# The items that follow `keyword` in a find_package call, up to the next keyword, encoded.
function(_mud_keyword_items out keyword)
  get_property(keywords GLOBAL PROPERTY _MUD_FIND_KEYWORDS)
  set(items "")
  set(inside FALSE)
  foreach(arg IN LISTS ARGN)
    if(arg IN_LIST keywords)
      set(inside FALSE)
      if(arg STREQUAL keyword)
        set(inside TRUE)
      endif()
    elseif(inside)
      list(APPEND items "${arg}")
    endif()
  endforeach()
  set(${out} "${items}" PARENT_SCOPE)
endfunction()

# The same, decoded.
function(_mud_keyword_values out keyword)
  _mud_keyword_items(items ${keyword} ${ARGN})
  _mud_decode_list(values ${items})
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

# Whether one of the folders in ARGN holds a Find module for `name` spelled exactly so. EXISTS
# ignores case where the file system does; the names a glob lists are compared exactly.
function(_mud_find_module_in out name)
  set(found FALSE)
  foreach(dir IN LISTS ARGN)
    file(GLOB candidates LIST_DIRECTORIES false "${dir}/Find${name}.cmake")
    foreach(candidate IN LISTS candidates)
      get_filename_component(file "${candidate}" NAME)
      if(file STREQUAL "Find${name}.cmake")
        set(found TRUE)
      endif()
    endforeach()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# CMAKE_MODULE_PATH without the hook's own folder of Find modules: the folders a Find module of
# the library's or of CMake's can come from.
function(_mud_module_path out)
  get_property(ours GLOBAL PROPERTY _MUD_MODULES)
  set(dirs "${CMAKE_MODULE_PATH}")
  list(REMOVE_ITEM dirs "${ours}")
  set(${out} "${dirs}" PARENT_SCOPE)
endfunction()

# CMAKE_MODULE_PATH as a Find module left it that ran with only the folders `searched` of `saved`
# on it: `saved`, with what the module put before and after those folders, and without those it
# took off. A module that put a path of its own in its place leaves that one.
function(_mud_module_path_after out saved searched)
  set(before "")
  set(after "")
  set(left "")
  foreach(dir IN LISTS CMAKE_MODULE_PATH)
    if(dir IN_LIST searched)
      list(APPEND left "${dir}")
    elseif(left)
      list(APPEND after "${dir}")
    else()
      list(APPEND before "${dir}")
    endif()
  endforeach()
  if(left)
    list(REMOVE_ITEM searched ${left})
    if(saved AND searched)
      list(REMOVE_ITEM saved ${searched})
    endif()
    set(before ${before} ${saved} ${after})
  endif()
  set(${out} "${before}" PARENT_SCOPE)
endfunction()

function(_mud_has_find_module out name)
  _mud_module_path(dirs)
  _mud_find_module_in(found "${name}" ${dirs} "${CMAKE_ROOT}/Modules")
  set(${out} ${found} PARENT_SCOPE)
endfunction()

# The store entries whose packages are being loaded: those of the store lookups in progress, and
# of the lookups answered from their prefixes.
function(_mud_loading_entries out)
  set(entries "")
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  if(depth GREATER 0)
    math(EXPR last "${depth} - 1")
    foreach(d RANGE ${last})
      get_property(p GLOBAL PROPERTY _MUD_FRAME_${d}_PKG)
      if(p GREATER -1)
        list(APPEND entries ${p})
      endif()
    endforeach()
  endif()
  set(${out} "${entries}" PARENT_SCOPE)
endfunction()

# Whether the library being configured ships a Find module for `name`: one on CMAKE_MODULE_PATH
# inside its source tree, or inside the prefix of a store entry whose package is being loaded
# (DrogonConfig.cmake adds its own folder, which holds the FindUUID.cmake it installed) or of what
# that entry was built against (Qt's FindWrap modules, for another package of Qt's). A folder
# counts as given and with links resolved, the file's own links included. Entries that are parts of
# one library install into one tree elsewhere: a folder of the module path inside an entry stands
# for the same folder of every entry being loaded that was built against it (qt's lib/cmake/Qt6 is
# on it, and qt5compat installs FindWrapIconv.cmake there).
# `dirs_out` receives the folders of CMAKE_MODULE_PATH that supply the answer, less any whose
# Find<name>.cmake leads out of its tree: the module path of the lookup, so that no folder
# outside listed before them supplies the file.
function(_mud_library_module out dirs_out name)
  _mud_own_trees(trees SOURCE)
  _mud_loading_entries(entries)
  foreach(p IN LISTS entries)
    list(APPEND trees "${MUD_PKG_${p}_PREFIX}")
  endforeach()
  foreach(p IN LISTS entries)
    list(APPEND trees ${MUD_PKG_${p}_ROOTS})
  endforeach()
  list(REMOVE_DUPLICATES trees)
  _mud_module_path(module_path)
  set(shared "")
  foreach(p IN LISTS entries)
    foreach(root IN LISTS MUD_PKG_${p}_ROOTS)
      if(root STREQUAL MUD_PKG_${p}_PREFIX OR NOT IS_DIRECTORY "${root}")
        continue()
      endif()
      file(REAL_PATH "${root}" real_root)
      foreach(dir IN LISTS module_path)
        file(REAL_PATH "${dir}" real)
        cmake_path(IS_PREFIX real_root "${real}" NORMALIZE inside)
        if(inside)
          cmake_path(RELATIVE_PATH real BASE_DIRECTORY "${real_root}" OUTPUT_VARIABLE relative)
          list(APPEND shared "${MUD_PKG_${p}_PREFIX}/${relative}")
        endif()
      endforeach()
    endforeach()
  endforeach()
  list(APPEND module_path ${shared})
  list(REMOVE_DUPLICATES module_path)
  # The source tree first: a store entry's module answers only when the tree has none.
  set(found FALSE)
  set(dirs "")
  foreach(tree IN LISTS trees)
    if(NOT IS_DIRECTORY "${tree}")
      continue()
    endif()
    file(REAL_PATH "${tree}" real_tree)
    set(dirs "")
    foreach(dir IN LISTS module_path)
      get_filename_component(dir "${dir}" ABSOLUTE)
      if(NOT IS_DIRECTORY "${dir}")
        continue()
      endif()
      cmake_path(IS_PREFIX tree "${dir}" NORMALIZE as_given)
      file(REAL_PATH "${dir}" real)
      cmake_path(IS_PREFIX real_tree "${real}" NORMALIZE as_real)
      if(NOT as_given OR NOT as_real)
        continue()
      endif()
      if(EXISTS "${dir}/Find${name}.cmake")
        file(REAL_PATH "${dir}/Find${name}.cmake" real_file)
        cmake_path(IS_PREFIX real_tree "${real_file}" NORMALIZE file_inside)
        if(NOT file_inside)
          continue()
        endif()
      endif()
      list(APPEND dirs "${dir}")
    endforeach()
    _mud_find_module_in(found "${name}" ${dirs})
    if(found)
      break()
    endif()
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
  set(${dirs_out} "${dirs}" PARENT_SCOPE)
endfunction()

# Whether the first Find<name>.cmake in the folders of ARGN finds programs only: it calls
# find_program, and no find_library, find_path, find_file, find_package, find_dependency,
# pkg_check_modules or pkg_search_module (comments left out). Such a module of the project's
# (Dolphin's FindPowerShell.cmake) looks up a tool, as CMake's own tool modules do.
function(_mud_program_module out name)
  set(${out} FALSE PARENT_SCOPE)
  set(module "")
  foreach(dir IN LISTS ARGN)
    file(GLOB candidates LIST_DIRECTORIES false "${dir}/Find${name}.cmake")
    foreach(candidate IN LISTS candidates)
      get_filename_component(file "${candidate}" NAME)
      if(module STREQUAL "" AND file STREQUAL "Find${name}.cmake")
        set(module "${candidate}")
      endif()
    endforeach()
  endforeach()
  if(module STREQUAL "")
    return()
  endif()
  file(STRINGS "${module}" lines)
  set(code "")
  set(closing "")
  foreach(line IN LISTS lines)
    # What is left of the line: a bracket comment is skipped to its closing bracket, which may be
    # on a later line, and a line comment to the end of the line.
    while(NOT line STREQUAL "")
      if(NOT closing STREQUAL "")
        string(FIND "${line}" "${closing}" at)
        if(at EQUAL -1)
          break()
        endif()
        string(LENGTH "${closing}" length)
        math(EXPR at "${at} + ${length}")
        string(SUBSTRING "${line}" ${at} -1 line)
        set(closing "")
        continue()
      endif()
      string(FIND "${line}" "#" at)
      if(at EQUAL -1)
        string(APPEND code " ${line}")
        break()
      endif()
      string(SUBSTRING "${line}" 0 ${at} before)
      string(APPEND code " ${before}")
      string(SUBSTRING "${line}" ${at} -1 line)
      if(line MATCHES "^#\\[(=*)\\[")
        set(closing "]${CMAKE_MATCH_1}]")
        string(LENGTH "${CMAKE_MATCH_0}" length)
        string(SUBSTRING "${line}" ${length} -1 line)
      else()
        break()
      endif()
    endwhile()
  endforeach()
  string(TOLOWER "${code}" code)
  set(call "[ \t]*\\(")
  if(code MATCHES "(^|[^a-z0-9_])find_program${call}" AND NOT code MATCHES
      "(^|[^a-z0-9_])(find_library|find_path|find_file|find_package|find_dependency|pkg_check_modules|pkg_search_module)${call}")
    set(${out} TRUE PARENT_SCOPE)
  endif()
endfunction()

# ARGN without the keywords in `keywords` and the values that follow them.
function(_mud_without out keywords)
  get_property(all GLOBAL PROPERTY _MUD_FIND_KEYWORDS)
  set(args "")
  set(skip FALSE)
  foreach(arg IN LISTS ARGN)
    if(arg IN_LIST keywords)
      set(skip TRUE)
      continue()
    elseif(arg IN_LIST all)
      set(skip FALSE)
    endif()
    if(NOT skip)
      list(APPEND args "${arg}")
    endif()
  endforeach()
  set(${out} "${args}" PARENT_SCOPE)
endfunction()

# Whether `dir` lies inside one of the folders in ARGN, and not in the redirects folder, where the
# hook's own answers are. Compared as given and with links resolved.
function(_mud_in_trees out dir)
  set(${out} FALSE PARENT_SCOPE)
  if(NOT IS_DIRECTORY "${dir}")
    return()
  endif()
  file(REAL_PATH "${dir}" real)
  if(CMAKE_FIND_PACKAGE_REDIRECTS_DIR)
    file(REAL_PATH "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}" stubs)
    cmake_path(IS_PREFIX stubs "${real}" NORMALIZE in_stubs)
    if(in_stubs)
      return()
    endif()
  endif()
  foreach(tree IN LISTS ARGN)
    if(NOT IS_DIRECTORY "${tree}")
      continue()
    endif()
    file(REAL_PATH "${tree}" real_tree)
    cmake_path(IS_PREFIX tree "${dir}" NORMALIZE as_given)
    cmake_path(IS_PREFIX real_tree "${real}" NORMALIZE as_real)
    if(as_given AND as_real)
      set(${out} TRUE PARENT_SCOPE)
      return()
    endif()
  endforeach()
endfunction()

# The folders that hold a config file of the library's own for find_package(<name> ARGN), each
# searched as CMake searches a prefix, so that the file may be a few levels down; empty when
# there is none, or when <name>_DIR points elsewhere, because CMake would read <name>_DIR first.
# The library's own are those inside its source or build tree that it points the lookup at:
# <name>_DIR, CMAKE_PREFIX_PATH and the call's PATHS and HINTS. While a store entry's package is
# being loaded, its prefix and those of what it was built against are the entry's own trees, and
# each of them is also searched as a prefix, pointed at or not: a config package the entry
# installed is the entry's business, whether or not it loads alone (Qt's FindWrapZLIB.cmake looks
# up the Qt6BundledZLIB that Qt installed beside it). `entry_out` receives the entry whose trees
# hold the first such folder, or -1 for the library's own trees.
function(_mud_library_config out entry_out name)
  set(${out} "" PARENT_SCOPE)
  set(${entry_out} -1 PARENT_SCOPE)
  _mud_own_trees(library_trees "SOURCE;BINARY")
  set(store_trees "")
  _mud_loading_entries(entries)
  foreach(p IN LISTS entries)
    list(APPEND store_trees ${MUD_PKG_${p}_ROOTS})
  endforeach()

  set(dirs "")
  if(DEFINED ${name}_DIR AND ${name}_DIR AND NOT "${${name}_DIR}" MATCHES "-NOTFOUND$")
    get_filename_component(dir "${${name}_DIR}" ABSOLUTE)
    _mud_in_trees(inside "${dir}" ${library_trees} ${store_trees})
    if(inside)
      list(APPEND dirs "${dir}")
    else()
      # Left by a stub of an earlier refusal, the redirects folder is read before it anyway.
      set(stub FALSE)
      if(CMAKE_FIND_PACKAGE_REDIRECTS_DIR AND IS_DIRECTORY "${dir}")
        file(REAL_PATH "${dir}" real)
        file(REAL_PATH "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}" stubs)
        cmake_path(COMPARE "${real}" EQUAL "${stubs}" stub)
      endif()
      if(NOT stub)
        return()
      endif()
    endif()
  endif()
  _mud_keyword_items(paths PATHS ${ARGN})
  _mud_keyword_items(hints HINTS ${ARGN})
  set(candidates "")
  foreach(dir IN LISTS CMAKE_PREFIX_PATH)
    _mud_encode(dir "${dir}")
    list(APPEND candidates "${dir}")
  endforeach()
  foreach(dir IN LISTS candidates paths hints)
    _mud_decode(dir "${dir}")
    get_filename_component(dir "${dir}" ABSOLUTE)
    _mud_in_trees(inside "${dir}" ${library_trees} ${store_trees})
    if(inside)
      list(APPEND dirs "${dir}")
    endif()
  endforeach()
  list(APPEND dirs ${store_trees})
  if(NOT dirs)
    return()
  endif()

  _mud_keyword_values(names NAMES ${ARGN})
  _mud_keyword_values(configs CONFIGS ${ARGN})
  if(NOT configs)
    foreach(n IN LISTS name names)
      string(TOLOWER "${n}" lower)
      list(APPEND configs "${n}Config.cmake" "${lower}-config.cmake")
    endforeach()
  endif()
  set(holding "")
  foreach(dir IN LISTS dirs)
    foreach(config IN LISTS configs)
      file(GLOB candidates LIST_DIRECTORIES false "${dir}/${config}" "${dir}/*/${config}"
        "${dir}/*/*/${config}" "${dir}/*/*/*/${config}")
      foreach(candidate IN LISTS candidates)
        get_filename_component(file "${candidate}" NAME)
        if(file STREQUAL config)
          list(APPEND holding "${dir}")
        endif()
      endforeach()
    endforeach()
  endforeach()
  list(REMOVE_DUPLICATES holding)
  if(holding)
    list(GET holding 0 first)
    _mud_in_trees(own "${first}" ${library_trees})
    if(NOT own)
      foreach(p IN LISTS entries)
        _mud_in_trees(inside "${first}" ${MUD_PKG_${p}_ROOTS})
        if(inside)
          set(${entry_out} ${p} PARENT_SCOPE)
        endif()
      endforeach()
    endif()
  endif()
  set(${out} "${holding}" PARENT_SCOPE)
endfunction()

# --- The request log --------------------------------------------------------------------------

# JSON written with the character 1 for each of its quotes, so that one pass escapes every value
# between them: a record of eight texts is written for each lookup.
function(_mud_json_text out text)
  string(REPLACE "\\" "\\\\" text "${text}")
  string(REPLACE "\"" "\\\"" text "${text}")
  string(REPLACE "\n" "\\n" text "${text}")
  string(REPLACE "\r" "\\r" text "${text}")
  string(REPLACE "\t" "\\t" text "${text}")
  string(ASCII 1 q)
  string(REPLACE "${q}" "\"" text "${text}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(_mud_json out value)
  string(ASCII 1 q)
  _mud_json_text(text "${q}${value}${q}")
  set(${out} "${text}" PARENT_SCOPE)
endfunction()

function(_mud_json_bool out value)
  if(value)
    set(${out} "true" PARENT_SCOPE)
  else()
    set(${out} "false" PARENT_SCOPE)
  endif()
endfunction()

# Adds record `i` to the log as it stands. A record is written when its lookup ends, and before
# that when it starts something that may stop the configure (_mud_log_start): the last line of an
# index counts. Lines are only ever added, because a large package makes thousands of lookups (Qt
# with its plugins), and each is a file opened and closed, so none is added that says nothing new.
function(_mud_log_record i)
  get_property(log GLOBAL PROPERTY _MUD_LOG)
  get_property(head GLOBAL PROPERTY _MUD_REQUEST_${i}_HEAD)
  get_property(answer GLOBAL PROPERTY _MUD_REQUEST_${i}_ANSWER)
  get_property(found GLOBAL PROPERTY _MUD_REQUEST_${i}_FOUND)
  get_property(targets GLOBAL PROPERTY _MUD_REQUEST_${i}_TARGETS)
  get_property(reason GLOBAL PROPERTY _MUD_REQUEST_${i}_REASON)
  get_property(where GLOBAL PROPERTY _MUD_REQUEST_${i}_WHERE)
  get_property(message GLOBAL PROPERTY _MUD_REQUEST_${i}_MESSAGE)
  _mud_json_bool(found "${found}")
  string(ASCII 1 q)
  set(items "")
  if(NOT "${targets}" STREQUAL "")
    list(JOIN targets "${q},${q}" items)
    set(items "${q}${items}${q}")
  endif()
  _mud_json_text(rest "${q}answer${q}:${q}${answer}${q},${q}found${q}:${found},${q}targets${q}:[${items}],${q}reason${q}:${q}${reason}${q},${q}where${q}:${q}${where}${q},${q}message${q}:${q}${message}${q}")
  file(APPEND "${log}" "{\"index\":${i},${head},${rest}}\n")
  _mud_write_found("")
endfunction()

# An open configure (below, "An open configure") does not see how CMake's own search ends: the
# names CMake has recorded as found so far, one a line, are written beside the log instead, when
# they changed, with `end` after them: "." once the top-level directory is through.
function(_mud_write_found end)
  get_property(open GLOBAL PROPERTY _MUD_STATE_MUD_OPEN)
  if(open)
    get_property(log GLOBAL PROPERTY _MUD_LOG)
    get_filename_component(folder "${log}" DIRECTORY)
    get_property(found GLOBAL PROPERTY PACKAGES_FOUND)
    list(JOIN found "\n" found)
    set(text "${found}\n${end}\n")
    get_property(written GLOBAL PROPERTY _MUD_FOUND_WRITTEN)
    if(NOT "${text}" STREQUAL "${written}")
      file(WRITE "${folder}/found.txt" "${text}")
      set_property(GLOBAL PROPERTY _MUD_FOUND_WRITTEN "${text}")
    endif()
  endif()
endfunction()

# Starts the record of one lookup, with `answer` and not found until _mud_finish says otherwise.
# It is in the log from then on, or from _mud_log_start. Also starts the frame that collects
# the imported targets the lookup creates in this directory. Any further arguments are the
# components the lookup requires, encoded.
function(_mud_begin kind name answer required quiet mode version url ref from)
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  math(EXPR count "${index} + 1")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_COUNT ${count})
  _mud_json_bool(required "${required}")
  _mud_json_bool(quiet "${quiet}")
  string(ASCII 1 q)
  set(components "")
  set(separator "")
  foreach(component IN LISTS ARGN)
    _mud_decode(component "${component}")
    string(APPEND components "${separator}${q}${component}${q}")
    set(separator ",")
  endforeach()
  _mud_json_text(head "${q}depth${q}:${depth},${q}kind${q}:${q}${kind}${q},${q}name${q}:${q}${name}${q},${q}required${q}:${required},${q}quiet${q}:${quiet},${q}mode${q}:${q}${mode}${q},${q}version${q}:${q}${version}${q},${q}components${q}:[${components}],${q}url${q}:${q}${url}${q},${q}ref${q}:${q}${ref}${q},${q}from${q}:${q}${from}${q}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_HEAD "${head}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER "${answer}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_FOUND FALSE)
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_TARGETS "")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_REASON "")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_WHERE "")

  get_directory_property(before IMPORTED_TARGETS)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD ${index})
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_BEFORE "${before}")
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_CHILDREN "")
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_LOOKUP "${name}")
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_CONFINES FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_FREE FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_OPENS FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PROGRAMS FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_STUB_UNFOUND FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SAVED FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_OWN_MODULE FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_BY_MUD FALSE)
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PKG -1)
  set_property(GLOBAL PROPERTY _MUD_FRAME_SAVED_${depth} FALSE)
  math(EXPR depth "${depth} + 1")
  set_property(GLOBAL PROPERTY _MUD_DEPTH ${depth})
endfunction()

# Logs the lookup just started as it stands: CMake's search, or a file it loads, comes next, and
# may stop the configure.
function(_mud_log_start)
  get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  math(EXPR index "${index} - 1")
  _mud_log_record(${index})
endfunction()

# Adds to the record of the lookup just started the names after its NAMES, in ARGN, which it looks
# for in place of its own: by one of them mud maps it to a package.
function(_mud_add_names)
  if(NOT ARGN)
    return()
  endif()
  set(names "")
  foreach(name IN LISTS ARGN)
    _mud_json(name "${name}")
    list(APPEND names "${name}")
  endforeach()
  list(JOIN names "," names)
  get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  math(EXPR index "${index} - 1")
  set_property(GLOBAL APPEND_STRING PROPERTY _MUD_REQUEST_${index}_HEAD ",\"names\":[${names}]")
endfunction()

# The imported targets frame `depth` has created so far: `created_out` with those of the lookups
# nested in it, `own_out` without.
function(_mud_frame_targets own_out created_out depth)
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
  set(${own_out} "${own}" PARENT_SCOPE)
  set(${created_out} "${created}" PARENT_SCOPE)
endfunction()

# The imported targets of a directory are seen in it and below alone, so that what is looked at when
# the whole project was read does not reach those that a folder of the project looked up for itself
# (zeal, coturn). Deferred to the end of each such directory: what they give, for
# _mud_shared_folders (gen.cpp), as _MUD_IMPORTED_<directory>_<target>_{FOLDERS,LINKS,FILES}.
function(_mud_note_imported)
  get_property(dir DIRECTORY PROPERTY SOURCE_DIR)
  get_property(targets DIRECTORY PROPERTY IMPORTED_TARGETS)
  foreach(target IN LISTS targets)
    get_target_property(folders "${target}" INTERFACE_INCLUDE_DIRECTORIES)
    get_target_property(links "${target}" INTERFACE_LINK_LIBRARIES)
    _mud_locations(files "${target}")
    foreach(kind IN ITEMS folders links files)
      if(${kind})
        string(TOUPPER "${kind}" upper)
        set_property(GLOBAL PROPERTY "_MUD_IMPORTED_${dir}_${target}_${upper}" "${${kind}}")
      endif()
    endforeach()
  endforeach()
endfunction()

# Ends the innermost frame and its record. `out` receives the imported targets the lookup
# created, without those of the lookups nested in it, so that each target belongs to one record.
# An optional fourth argument is why the answer is what it is.
function(_mud_finish out answer found)
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  set_property(GLOBAL PROPERTY _MUD_DEPTH ${depth})
  get_property(index GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD)
  _mud_frame_targets(own created ${depth})
  get_property(project GLOBAL PROPERTY _MUD_STATE_MUD_PROJECT)
  get_property(store GLOBAL PROPERTY _MUD_STATE_MUD_STORE_PREFIXES)
  if(depth EQUAL 0 AND project AND store)
    get_property(noted DIRECTORY PROPERTY _MUD_NOTES_IMPORTED)
    get_property(parent_dir DIRECTORY PROPERTY PARENT_DIRECTORY)
    if(NOT noted AND parent_dir) # the top-level directory's are seen
      set_property(DIRECTORY PROPERTY _MUD_NOTES_IMPORTED TRUE)
      cmake_language(DEFER CALL _mud_note_imported)
    endif()
  endif()
  if(ARGC GREATER 3)
    set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_REASON "${ARGV3}")
  endif()
  if(depth GREATER 0)
    math(EXPR parent "${depth} - 1")
    set_property(GLOBAL APPEND PROPERTY _MUD_FRAME_${parent}_CHILDREN ${created})
  endif()
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER "${answer}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_FOUND "${found}")
  set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_TARGETS "${own}")
  _mud_log_record(${index})
  set(${out} "${own}" PARENT_SCOPE)
endfunction()

# The pkg-config modules that a store entry's own config file finds (fluidsynth's asks for dbus-1),
# or CMake's Find module that is given the entry (FindSQLite3 asks for sqlite3, for a hint), are that
# library's lookups and not the project's. FindPkgConfig keeps each found module as a
# cache entry, which does not say who asked, so the cache also holds `<prefix>=<module>=<package>`
# of each in MUD_LIBRARY_MODULES, for as long (driver/adopt.cpp, found_modules). `out` is
# `<prefix>=<module>=` of every module in the cache.
function(_mud_cached_modules out)
  get_cmake_property(entries CACHE_VARIABLES)
  list(FILTER entries INCLUDE REGEX "._MODULE_NAME$")
  set(modules "")
  foreach(entry IN LISTS entries)
    string(REGEX REPLACE "_MODULE_NAME$" "" prefix "${entry}")
    list(APPEND modules "${prefix}=$CACHE{${entry}}=")
  endforeach()
  set(${out} "${modules}" PARENT_SCOPE)
endfunction()

# Notes the modules found since frame `depth` began, which loaded entry `pkg`. A frame nested in
# another ends first, so each is the innermost package's.
function(_mud_note_library_modules depth pkg)
  get_property(before GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULES)
  _mud_cached_modules(modules)
  if(before)
    list(REMOVE_ITEM modules ${before})
  endif()
  set(noted "${MUD_LIBRARY_MODULES}")
  foreach(module IN LISTS modules)
    string(FIND ";${noted}" ";${module}" at)
    if(at EQUAL -1)
      list(APPEND noted "${module}${MUD_PKG_${pkg}_NAME}")
    endif()
  endforeach()
  if(NOT "${noted}" STREQUAL "${MUD_LIBRARY_MODULES}")
    set(MUD_LIBRARY_MODULES "${noted}" CACHE INTERNAL "")
  endif()
endfunction()

# --- Answers ----------------------------------------------------------------------------------

# The "not found" answer: a config file in the redirects folder that sets <Name>_FOUND to FALSE,
# with a version file that accepts any version. CMake reads that folder before anything else in
# every mode, and such a file ends the lookup. One pair per name the call may look for.
# Every name here was checked on the way into the provider, so the file names stay in the folder.
function(_mud_stub_files out name)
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
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# The config file sets the variables of the name the lookup was made under, which is not the
# file's own spelling when a file system that ignores case finds it for another spelling.
function(_mud_write_stubs name message)
  _mud_stub_files(files "${name}" ${ARGN})
  _mud_quoted(message "${message}")
  set(config_text "set(\${CMAKE_FIND_PACKAGE_NAME}_FOUND FALSE)\nset(\${CMAKE_FIND_PACKAGE_NAME}_NOT_FOUND_MESSAGE ${message})\n")
  set(version_text "set(PACKAGE_VERSION \"\${PACKAGE_FIND_VERSION}\")\nset(PACKAGE_VERSION_COMPATIBLE TRUE)\nset(PACKAGE_VERSION_EXACT TRUE)\n")
  foreach(file IN LISTS files)
    if(file MATCHES "[Vv]ersion\\.cmake$")
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${file}" "${version_text}")
    else()
      file(WRITE "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/${file}" "${config_text}")
    endif()
  endforeach()
endfunction()

# Removes the stubs an earlier refusal left that a lookup of any of `names` with the arguments
# ARGN would read, whatever the spelling they were written under: a file system that ignores
# case finds LibeventConfig.cmake for find_package(LibEvent).
#
# The other spelling CMake's config search reads, `<name in lower case>-config.cmake`, goes too:
# CPM.cmake writes it there before it fetches (and FetchContent does for OVERRIDE_FIND_PACKAGE),
# naming the subdirectory it is about to add. A lookup the hook answers takes that subdirectory's
# place, and the file, which defines no target, would end the search for the store's.
function(_mud_remove_stubs names)
  set(wanted "")
  foreach(name IN LISTS names)
    _mud_stub_files(files "${name}" ${ARGN})
    list(APPEND wanted ${files})
    string(TOLOWER "${name}" lower)
    list(APPEND wanted "${lower}-config.cmake" "${lower}-config-version.cmake")
  endforeach()
  list(TRANSFORM wanted TOLOWER)
  file(GLOB present LIST_DIRECTORIES false "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}/*")
  foreach(file IN LISTS present)
    get_filename_component(base "${file}" NAME)
    string(TOLOWER "${base}" base)
    if(base IN_LIST wanted)
      file(REMOVE "${file}")
    endif()
  endforeach()
endfunction()

# Loads the packages store entry `pkg` was built against, dependencies first, once per
# directory: installed config files of static libraries name their dependencies' targets
# without looking them up. ARGN is added to each lookup (GLOBAL). A package that loads nothing
# without components is asked for all of them.
function(_mud_load_closure pkg)
  foreach(dep IN LISTS MUD_PKG_${pkg}_BUILT_AGAINST)
    string(TOLOWER "${dep}" lower)
    get_property(done DIRECTORY PROPERTY "_MUD_LOADED_${lower}")
    if(NOT done)
      set_property(DIRECTORY PROPERTY "_MUD_LOADED_${lower}" TRUE)
      set(_mud_from_hook TRUE)
      _mud_components(components "${dep}")
      find_package("${dep}" QUIET ${components} ${ARGN})
    endif()
  endforeach()
endfunction()

# `COMPONENTS` and the components known name `name` must be asked for, or nothing.
function(_mud_components out name)
  string(TOLOWER "${name}" lower)
  list(FIND MUD_NAMES_LOWER "${lower}" k)
  set(result "")
  if(k GREATER -1 AND NOT "${MUD_NAME_${k}_COMPONENTS}" STREQUAL "")
    set(result COMPONENTS ${MUD_NAME_${k}_COMPONENTS})
  endif()
  set(${out} "${result}" PARENT_SCOPE)
endfunction()

# Looks Threads up once in this directory before a store package is loaded, when a language
# that FindThreads needs is enabled: installed config files link Threads::Threads without
# looking it up (harfbuzz, lcms2). Through the provider, so it is answered as the allowlist says.
# ARGN is added to the lookup (GLOBAL).
function(_mud_load_threads)
  get_property(done DIRECTORY PROPERTY _MUD_LOADED_THREADS)
  if(done OR TARGET Threads::Threads OR NOT "Threads" IN_LIST MUD_SYSTEM_ALLOWLIST)
    return()
  endif()
  get_property(languages GLOBAL PROPERTY ENABLED_LANGUAGES)
  if(NOT "C" IN_LIST languages AND NOT "CXX" IN_LIST languages)
    return()
  endif()
  set_property(DIRECTORY PROPERTY _MUD_LOADED_THREADS TRUE)
  set(_mud_from_hook TRUE)
  find_package(Threads QUIET ${ARGN})
endfunction()

# Points CMake's own search for `name` at known name `k`, under the caller's spelling and the
# entry's: the entry's find-variables, <Name>_ROOT and, with a usable config file, <Name>_DIR.
# `scope` is empty or PARENT_SCOPE; ARGN are the lookup's arguments. A stub left by an earlier
# refusal of this name in this configure, in any spelling, is removed.
macro(_mud_point_at_store name k scope)
  list(GET MUD_NAME_PKG ${k} _mud_p)
  foreach(_mud_v IN LISTS MUD_PKG_${_mud_p}_VARIABLES)
    set("${MUD_PKG_${_mud_p}_VARIABLE_${_mud_v}_NAME}" "${MUD_PKG_${_mud_p}_VARIABLE_${_mud_v}_VALUE}" ${scope})
  endforeach()
  foreach(_mud_n IN ITEMS "${name}" "${MUD_NAME_${k}_FIND}")
    set("${_mud_n}_ROOT" "${MUD_PKG_${_mud_p}_PREFIX}" ${scope})
    if(NOT "${MUD_NAME_${k}_DIR}" STREQUAL "")
      set("${_mud_n}_DIR" "${MUD_NAME_${k}_DIR}" ${scope})
    endif()
  endforeach()
  _mud_remove_stubs("${name};${MUD_NAME_${k}_FIND}" ${ARGN})
endmacro()

# The lookup that answers `name` from known name `k`: `lookup_out` receives the name to look up
# and `args_out` its arguments, `module_out` whether a Find module may answer it and `own_out`
# whether that is one on the library's module path. Those are the original ones, in Module mode for a Module-only
# name, and kept to the store: HINTS and PATHS are dropped, and a search for config files skips
# every place outside CMAKE_PREFIX_PATH and <Name>_ROOT, and CMAKE_PREFIX_PATH too when the entry
# has a config file for the name.
#
# Names compare without regard to case, file names on most file systems with it. A search for a
# Find module uses the entry's spelling unless one with the caller's exists; a search for config
# files looks for both spellings.
function(_mud_store_lookup lookup_out args_out module_out own_out name k)
  _mud_without(args "HINTS;PATHS" ${ARGN})
  if(MUD_NAME_${k}_MODULE_ONLY)
    # MODULE does not go with any keyword of the Config-mode signature.
    get_property(config_keywords GLOBAL PROPERTY _MUD_CONFIG_KEYWORDS)
    _mud_without(args "${config_keywords}" ${args})
    if(NOT "MODULE" IN_LIST args)
      list(APPEND args MODULE)
    endif()
  endif()

  set(canonical "${MUD_NAME_${k}_FIND}")
  set(lookup "${name}")
  set(config_only FALSE)
  _mud_mode(mode ${args})
  if(mode STREQUAL "config")
    set(config_only TRUE)
  else()
    _mud_has_find_module(own_spelling "${name}")
    if(NOT own_spelling)
      _mud_has_find_module(entry_spelling "${canonical}")
      if(entry_spelling OR mode STREQUAL "module")
        set(lookup "${canonical}")
      else()
        set(config_only TRUE)
      endif()
    endif()
  endif()
  if(config_only)
    if(NOT name STREQUAL canonical AND NOT "NAMES" IN_LIST args AND NOT "CONFIGS" IN_LIST args)
      list(APPEND args NAMES "${canonical}" "${name}")
    endif()
    list(APPEND args NO_CMAKE_ENVIRONMENT_PATH NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY
      NO_CMAKE_SYSTEM_PATH NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
    if(NOT "${MUD_NAME_${k}_DIR}" STREQUAL "")
      # <Name>_DIR gives the file and <Name>_ROOT the entry, so nothing is left to re-root. CMake
      # would re-root its ignored paths all the same, a tenth of a second a lookup on macOS.
      list(APPEND args NO_CMAKE_PATH NO_CMAKE_FIND_ROOT_PATH)
    endif()
  endif()
  set(module TRUE)
  set(own FALSE)
  if(config_only)
    set(module FALSE)
  else()
    _mud_module_path(module_path)
    _mud_find_module_in(own "${lookup}" ${module_path})
  endif()
  set(${lookup_out} "${lookup}" PARENT_SCOPE)
  set(${args_out} "${args}" PARENT_SCOPE)
  set(${module_out} ${module} PARENT_SCOPE)
  set(${own_out} ${own} PARENT_SCOPE)
endfunction()

# --- The module folders of packages -------------------------------------------------------------

# A package may add folders of its own to CMAKE_MODULE_PATH when it is loaded, and the packages made
# against it count on them: Qt's config file adds the folder of its FindWrap modules, which the
# config files of its other packages look for. Where a package's files are is no preference of how
# to search, but it is a variable of the scope the package was loaded in, and that scope ends (the
# hook's own loads of a closure) or does not take it (mud-deps.cmake's, _mud_propagate). So each
# such folder is noted once its package is loaded, and is on the path again, after what is there,
# when that package or one made against it is.
function(_mud_note_module_folders pkg)
  get_property(noted GLOBAL PROPERTY _MUD_MODULE_FOLDERS)
  foreach(dir IN LISTS CMAKE_MODULE_PATH)
    if(IS_ABSOLUTE "${dir}" AND NOT dir IN_LIST noted)
      _mud_path_under(inside "${dir}" "${MUD_PKG_${pkg}_PREFIX}")
      if(inside)
        set_property(GLOBAL APPEND PROPERTY _MUD_MODULE_FOLDERS "${dir}")
      endif()
    endif()
  endforeach()
endfunction()

# CMAKE_MODULE_PATH for the load of store entry `pkg`, whose closure has been loaded.
function(_mud_entry_module_path out pkg)
  set(path "${CMAKE_MODULE_PATH}")
  get_property(noted GLOBAL PROPERTY _MUD_MODULE_FOLDERS)
  foreach(dir IN LISTS noted)
    if(NOT dir IN_LIST path)
      _mud_path_under(inside "${dir}" ${MUD_PKG_${pkg}_ROOTS})
      if(inside)
        list(APPEND path "${dir}")
      endif()
    endif()
  endforeach()
  set(${out} "${path}" PARENT_SCOPE)
endfunction()

# --- Search roots -----------------------------------------------------------------------------

# A lookup answered from the store searches the entry's prefix and those of its dependencies
# only: CMAKE_FIND_ROOT_PATH with the ONLY modes re-roots every other place CMake would look, the
# SDK and /usr included, where a Find module would otherwise find the machine's copy. A lookup
# nested in it that is not answered from the store searches as the library asked.
set_property(GLOBAL PROPERTY _MUD_ROOT_VARIABLES CMAKE_FIND_ROOT_PATH
  CMAKE_FIND_ROOT_PATH_MODE_INCLUDE CMAKE_FIND_ROOT_PATH_MODE_LIBRARY
  CMAKE_FIND_ROOT_PATH_MODE_PACKAGE CMAKE_FIND_LIBRARY_SUFFIXES)

# The library file names a search confined to the store takes, in `out`. On Windows a library
# often adds to the name of its static library, so that its DLL's import library can take
# <name>.lib (zstd_static.lib, SDL2-static.lib), and to the name of its Debug build, which the dev profile builds
# there (hiredisd.lib). The store holds one build of each library, so there a
# find_library of <name>, as a Find module writes it for every system, also takes those names.
function(_mud_store_suffixes out)
  set(suffixes "${CMAKE_FIND_LIBRARY_SUFFIXES}")
  if(WIN32 AND CMAKE_STATIC_LIBRARY_SUFFIX STREQUAL ".lib")
    foreach(suffix IN ITEMS _static.lib -static.lib d.lib _staticd.lib -staticd.lib)
      if(NOT suffix IN_LIST suffixes)
        list(APPEND suffixes "${suffix}")
      endif()
    endforeach()
  endif()
  set(${out} "${suffixes}" PARENT_SCOPE)
endfunction()

# A lookup left to the machine (from-machine) searches as CMake does without mud: these, which
# mud's toolchain file sets, are unset for it and put back after it. PKG_CONFIG_EXECUTABLE is
# pointed at the machine's pkg-config for it.
set_property(GLOBAL PROPERTY _MUD_OPEN_VARIABLES CMAKE_IGNORE_PREFIX_PATH CMAKE_IGNORE_PATH
  CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH
  CMAKE_FIND_USE_PACKAGE_REGISTRY CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY PKG_CONFIG_EXECUTABLE)

# What a tool a dependency requires is searched with, on Windows (MUD_PROGRAM_FOLDERS).
set_property(GLOBAL PROPERTY _MUD_PROGRAM_VARIABLES CMAKE_SYSTEM_PROGRAM_PATH)

# Saves the search-root variables as the calling function sees them under `key`. A macro, like
# the one below, so that it reads and sets the scope of the function that calls it.
macro(_mud_roots_save key)
  _mud_vars_save(${key} _MUD_ROOT_VARIABLES)
endmacro()

# The same for the variables listed in the global property `list`.
macro(_mud_vars_save key list)
  get_property(_mud_vars GLOBAL PROPERTY ${list})
  foreach(_mud_v IN LISTS _mud_vars)
    if(DEFINED ${_mud_v})
      set_property(GLOBAL PROPERTY ${key}_SET_${_mud_v} TRUE)
      set_property(GLOBAL PROPERTY ${key}_VALUE_${_mud_v} "${${_mud_v}}")
    else()
      set_property(GLOBAL PROPERTY ${key}_SET_${_mud_v} FALSE)
    endif()
  endforeach()
  set_property(GLOBAL PROPERTY ${key} TRUE)
endmacro()

# Sets the variables saved under `key` in the scope that called the calling function.
macro(_mud_roots_load key)
  _mud_vars_load(${key} _MUD_ROOT_VARIABLES)
endmacro()

macro(_mud_vars_load key list)
  get_property(_mud_vars GLOBAL PROPERTY ${list})
  foreach(_mud_v IN LISTS _mud_vars)
    get_property(_mud_set GLOBAL PROPERTY ${key}_SET_${_mud_v})
    if(_mud_set)
      get_property(_mud_value GLOBAL PROPERTY ${key}_VALUE_${_mud_v})
      set(${_mud_v} "${_mud_value}" PARENT_SCOPE)
    else()
      unset(${_mud_v} PARENT_SCOPE)
    endif()
  endforeach()
endmacro()

# Whether the innermost lookup in progress is one of an open configure that a Find module of the
# project's own answers from the store. Such a module may look up more than the store's library
# (its FindFoo.cmake, for what foo needs), and that comes from where it came from before: the
# search is not confined, and find_library and kin look in the store's folders first
# (_mud_store_call).
function(_mud_in_free_lookup out)
  set(free FALSE)
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  if(depth GREATER 0)
    math(EXPR depth "${depth} - 1")
    get_property(free GLOBAL PROPERTY _MUD_FRAME_${depth}_FREE)
  endif()
  set(${out} ${free} PARENT_SCOPE)
endfunction()

# Enters a confined search. The variables the library had outside every confined search are kept
# for the lookups nested in it that are not answered from the store.
function(_mud_confine_enter)
  get_property(confined GLOBAL PROPERTY _MUD_CONFINED)
  if(confined EQUAL 0)
    _mud_roots_save(_MUD_LIBRARY_ROOTS)
  endif()
  math(EXPR confined "${confined} + 1")
  set_property(GLOBAL PROPERTY _MUD_CONFINED ${confined})
endfunction()

function(_mud_confine_leave)
  get_property(confined GLOBAL PROPERTY _MUD_CONFINED)
  math(EXPR confined "${confined} - 1")
  set_property(GLOBAL PROPERTY _MUD_CONFINED ${confined})
endfunction()

# The paths in the list `values`, with the generator expressions that only select where a value
# applies unwrapped ($<LINK_ONLY:...>, $<BUILD_INTERFACE:...>, $<INSTALL_INTERFACE:...>). Any
# other generator expression is left out, and so is a target `B::b`, which CMake on Windows takes for
# a path on the drive `B:`.
function(_mud_plain_paths out values)
  set(paths "")
  foreach(value IN LISTS values)
    while(value MATCHES "^\\$<(LINK_ONLY|BUILD_INTERFACE|INSTALL_INTERFACE):(.*)>$")
      set(value "${CMAKE_MATCH_2}")
    endwhile()
    if(NOT value MATCHES "\\$<|^[A-Za-z]::" AND IS_ABSOLUTE "${value}")
      list(APPEND paths "${value}")
    endif()
  endforeach()
  set(${out} "${paths}" PARENT_SCOPE)
endfunction()

# Whether `path`, or what it links to, lies under one of the folders in ARGN.
function(_mud_path_under out path)
  set(real "${path}")
  if(EXISTS "${path}")
    file(REAL_PATH "${path}" real)
  endif()
  foreach(root IN LISTS ARGN)
    cmake_path(IS_PREFIX root "${path}" NORMALIZE as_given)
    cmake_path(IS_PREFIX root "${real}" NORMALIZE as_real)
    if(as_given OR as_real)
      set(${out} TRUE PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} FALSE PARENT_SCOPE)
endfunction()

# Whether the library file `path` is the platform's: under the SDK on macOS, and on Linux under a
# platform root and one of the platform's libraries. A store entry may link those by path, as the
# leak checks let it install, and is no mixture for that in an open configure either. There
# CMAKE_OSX_SYSROOT may be empty: the SDK is then the compiler's own.
function(_mud_platform_library out path)
  set(${out} FALSE PARENT_SCOPE)
  set(sdks ${MUD_PLATFORM_SDK})
  if(IS_ABSOLUTE "${CMAKE_OSX_SYSROOT}" AND EXISTS "${CMAKE_OSX_SYSROOT}")
    file(REAL_PATH "${CMAKE_OSX_SYSROOT}" sdk)
    list(APPEND sdks "${CMAKE_OSX_SYSROOT}" "${sdk}")
  endif()
  if(sdks)
    _mud_path_under(under "${path}" ${sdks})
    if(under)
      set(${out} TRUE PARENT_SCOPE)
    endif()
  elseif(MUD_PLATFORM_ROOTS)
    _mud_path_under(under "${path}" ${MUD_PLATFORM_ROOTS})
    if(under)
      _mud_not_platform(why "${path}")
      if(NOT why)
        set(${out} TRUE PARENT_SCOPE)
      endif()
    endif()
  endif()
endfunction()

# Why the store answer of the lookup `name` reaches outside the folders in `roots` and an SDK of the
# machine that a store entry may name (MUD_SDKS), or empty:
# one of the imported targets in ARGN has a library, include folder or linked library file
# outside them, or, when `module` is true and a Find module answered, <Name>_LIBRARIES or
# <Name>_INCLUDE_DIRS (as the caller sees them) names a path outside them.
function(_mud_outside out roots name module)
  list(APPEND roots ${MUD_SDKS})
  set(real_roots "")
  foreach(root IN LISTS roots)
    if(EXISTS "${root}")
      file(REAL_PATH "${root}" real)
      list(APPEND real_roots "${real}")
    endif()
  endforeach()
  foreach(target IN LISTS ARGN)
    set(properties IMPORTED_LOCATION IMPORTED_IMPLIB INTERFACE_INCLUDE_DIRECTORIES
      INTERFACE_SYSTEM_INCLUDE_DIRECTORIES INTERFACE_LINK_LIBRARIES
      IMPORTED_LINK_INTERFACE_LIBRARIES)
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    if(configs)
      foreach(config IN LISTS configs)
        string(TOUPPER "${config}" config)
        list(APPEND properties IMPORTED_LOCATION_${config} IMPORTED_IMPLIB_${config}
          IMPORTED_LINK_INTERFACE_LIBRARIES_${config})
      endforeach()
    endif()
    foreach(property IN LISTS properties)
      get_target_property(values "${target}" ${property})
      if(NOT values)
        continue()
      endif()
      _mud_plain_paths(paths "${values}")
      foreach(path IN LISTS paths)
        _mud_path_under(inside "${path}" ${roots} ${real_roots})
        if(NOT inside AND property MATCHES "LINK_INTERFACE_LIBRARIES|INTERFACE_LINK_LIBRARIES")
          _mud_platform_library(inside "${path}")
        endif()
        if(NOT inside)
          set(${out} "${target} uses ${path}, which is outside the store" PARENT_SCOPE)
          return()
        endif()
      endforeach()
    endforeach()
  endforeach()
  if(module)
    string(TOUPPER "${name}" upper)
    foreach(variable IN ITEMS ${name}_LIBRARIES ${upper}_LIBRARIES ${name}_INCLUDE_DIRS
        ${upper}_INCLUDE_DIRS)
      _mud_plain_paths(paths "${${variable}}")
      foreach(path IN LISTS paths)
        _mud_path_under(inside "${path}" ${roots} ${real_roots})
        if(NOT inside AND variable MATCHES "_LIBRARIES$")
          _mud_platform_library(inside "${path}")
        endif()
        if(NOT inside)
          set(${out} "${variable} names ${path}, which is outside the store" PARENT_SCOPE)
          return()
        endif()
      endforeach()
    endforeach()
  endif()
  set(${out} "" PARENT_SCOPE)
endfunction()

# The variables of `ARGN` that name a file outside the folders `roots`, of those a Find module takes
# as they are, and drops them from the cache: vcpkg's find_package looks zlib up in its own folders
# into ZLIB_INCLUDE_DIR and ZLIB_LIBRARY first, and FindZLIB then looks for neither. The store's
# answer would be refused for them. Beside those named after the package, the ones that `file`, the
# module when it is CMake's own, looks for: FindOpenSSL's are LIB_EAY_DEBUG and SSL_EAY_RELEASE with
# Visual C++. The caller unsets the plain variables.
function(_mud_forget_outside out roots file)
  set(forgotten "")
  set(names ${ARGN})
  list(REMOVE_DUPLICATES names)
  set(variables "")
  foreach(n IN LISTS names)
    foreach(ending IN ITEMS INCLUDE_DIR INCLUDE_DIRS LIBRARY LIBRARIES LIBRARY_RELEASE LIBRARY_DEBUG)
      list(APPEND variables ${n}_${ending})
    endforeach()
  endforeach()
  _mud_searched_variables(searched "${file}")
  list(APPEND variables ${searched})
  list(REMOVE_DUPLICATES variables)
  foreach(variable IN LISTS variables)
    set(values "${${variable}}" "$CACHE{${variable}}")
    foreach(value IN LISTS values)
      if(IS_ABSOLUTE "${value}" AND NOT value MATCHES "^[A-Za-z]::")
        _mud_path_under(inside "${value}" ${roots})
        if(NOT inside)
          list(APPEND forgotten ${variable})
          unset(${variable} CACHE)
          break()
        endif()
      endif()
    endforeach()
  endforeach()
  set(${out} "${forgotten}" PARENT_SCOPE)
endfunction()

# The variables that the project's own Find<name>.cmake looks for and that hold what mud's load of
# the dependencies left in them, before the project asked for any (mud-deps.cmake). The module takes
# them for found and looks no further, and mark_as_advanced() then makes an empty cache entry of the
# name, under policies older than CMake 3.17, which the next lookup reads (thrift, libevent).
function(_mud_forget_left out name)
  set(${out} "" PARENT_SCOPE)
  get_property(left GLOBAL PROPERTY _MUD_LEFT_VARIABLES)
  if(NOT left)
    return()
  endif()
  _mud_module_path(module_path)
  set(file "")
  foreach(dir IN LISTS module_path)
    if(file STREQUAL "" AND EXISTS "${dir}/Find${name}.cmake")
      set(file "${dir}/Find${name}.cmake")
    endif()
  endforeach()
  _mud_searched_variables(variables "${file}")
  set(forgotten "")
  foreach(variable IN LISTS variables)
    get_property(value GLOBAL PROPERTY "_MUD_LEFT_VALUE_${variable}")
    if(variable IN_LIST left AND "${${variable}}" STREQUAL "${value}")
      list(APPEND forgotten "${variable}")
    endif()
  endforeach()
  set(${out} "${forgotten}" PARENT_SCOPE)
endfunction()

# The variables that the CMake file `file` gives to find_library, find_path and find_file.
function(_mud_searched_variables out file)
  set(variables "")
  if(EXISTS "${file}")
    file(STRINGS "${file}" calls REGEX "^[ \t]*find_(library|path|file)[ \t]*\\([ \t]*[A-Za-z0-9_]+")
    foreach(call IN LISTS calls)
      if(call MATCHES "\\([ \t]*([A-Za-z0-9_]+)")
        list(APPEND variables ${CMAKE_MATCH_1})
      endif()
    endforeach()
  endif()
  set(${out} "${variables}" PARENT_SCOPE)
endfunction()

# Whether `path` is the project's own: inside it or its build folder, and neither what vcpkg or
# Conan installed there nor in one of the store's folders in ARGN.
function(_mud_project_path out path)
  set(${out} FALSE PARENT_SCOPE)
  if(IS_ABSOLUTE "${path}" AND
      NOT path MATCHES "/vcpkg_installed/|/vcpkg/installed/|/[.]conan2/")
    _mud_own_trees(trees "SOURCE;BINARY")
    _mud_path_under(inside "${path}" ${trees})
    _mud_path_under(store "${path}" ${ARGN})
    if(inside AND NOT store)
      set(${out} TRUE PARENT_SCOPE)
    endif()
  endif()
endfunction()

# Whether the project has already told the Find module of `name` to take a copy of its own: a
# <Name>_LIBRARY or <Name>_INCLUDE_DIR that names a target it makes, or a folder of the project or
# of its build (ITK, for the GDCM it brings along: its zlib and expat). Not the store's, whose
# folders are in ARGN: an earlier lookup set that.
function(_mud_own_copy out name)
  set(${out} FALSE PARENT_SCOPE)
  _mud_has_find_module(module "${name}")
  if(NOT module)
    return()
  endif()
  string(TOUPPER "${name}" upper)
  foreach(variable IN ITEMS ${name}_LIBRARY ${upper}_LIBRARY ${name}_INCLUDE_DIR
      ${upper}_INCLUDE_DIR)
    foreach(value IN LISTS ${variable})
      if(TARGET "${value}")
        get_target_property(imported "${value}" IMPORTED)
        if(NOT imported)
          set(${out} TRUE PARENT_SCOPE)
          return()
        endif()
      else()
        _mud_project_path(own "${value}" ${ARGN})
        if(own)
          set(${out} TRUE PARENT_SCOPE)
          return()
        endif()
      endif()
    endforeach()
  endforeach()
endfunction()

# --- The machine (from-machine) ----------------------------------------------------------------

# Whether find_package(<name>) is left to the machine: `name` is in MUD_MACHINE (a pattern that
# ends in '*' stands for any ending, compared exactly), or the innermost lookup it is nested in
# that is answered from the store or from the machine is one from the machine. A store answer in
# between keeps what is nested in it the store's business. Called where _mud_state() has set the
# state, which a function sees of its caller.
function(_mud_machine_name out name)
  set(${out} FALSE PARENT_SCOPE)
  foreach(pattern IN LISTS MUD_MACHINE)
    if(pattern MATCHES "^(.*)[*]$")
      set(stem "${CMAKE_MATCH_1}")
      string(LENGTH "${stem}" length)
      string(SUBSTRING "${name}" 0 ${length} head)
      if(head STREQUAL stem)
        set(${out} TRUE PARENT_SCOPE)
        return()
      endif()
    elseif(name STREQUAL pattern)
      set(${out} TRUE PARENT_SCOPE)
      return()
    endif()
  endforeach()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  while(depth GREATER 0)
    math(EXPR depth "${depth} - 1")
    get_property(opens GLOBAL PROPERTY _MUD_FRAME_${depth}_OPENS)
    get_property(confines GLOBAL PROPERTY _MUD_FRAME_${depth}_CONFINES)
    if(opens)
      set(${out} TRUE PARENT_SCOPE)
      return()
    elseif(confines)
      return()
    endif()
  endwhile()
endfunction()

# The environment variables CMake's search and Find modules read, as the user has them, for the
# outermost lookup left to the machine; put back when it ends. The process environment is
# global, so only the outermost one swaps it.
function(_mud_machine_env_enter)
  _mud_state()
  get_property(count GLOBAL PROPERTY _MUD_MACHINE_DEPTH)
  if(count EQUAL 0)
    foreach(v IN LISTS MUD_MACHINE_ENV)
      if(DEFINED ENV{${v}})
        set_property(GLOBAL PROPERTY _MUD_ENV_SAVED_SET_${v} TRUE)
        set_property(GLOBAL PROPERTY _MUD_ENV_SAVED_${v} "$ENV{${v}}")
      else()
        set_property(GLOBAL PROPERTY _MUD_ENV_SAVED_SET_${v} FALSE)
      endif()
      if(DEFINED MUD_MACHINE_ENV_VALUE_${v})
        set(ENV{${v}} "${MUD_MACHINE_ENV_VALUE_${v}}")
      else()
        unset(ENV{${v}})
      endif()
    endforeach()
  endif()
  math(EXPR count "${count} + 1")
  set_property(GLOBAL PROPERTY _MUD_MACHINE_DEPTH ${count})
endfunction()

function(_mud_machine_env_leave)
  _mud_state()
  get_property(count GLOBAL PROPERTY _MUD_MACHINE_DEPTH)
  math(EXPR count "${count} - 1")
  set_property(GLOBAL PROPERTY _MUD_MACHINE_DEPTH ${count})
  if(count EQUAL 0)
    foreach(v IN LISTS MUD_MACHINE_ENV)
      get_property(was_set GLOBAL PROPERTY _MUD_ENV_SAVED_SET_${v})
      if(was_set)
        get_property(value GLOBAL PROPERTY _MUD_ENV_SAVED_${v})
        set(ENV{${v}} "${value}")
      else()
        unset(ENV{${v}})
      endif()
    endforeach()
  endif()
endfunction()

# Where the machine answered find_package(<name>) from, for `mud status` and `mud init`: the
# folder of its config file, else the first file or include folder of the targets in ARGN, else
# the first path of its result variables. Empty when it was not found.
function(_mud_where out name)
  set(${out} "" PARENT_SCOPE)
  string(TOUPPER "${name}" upper)
  foreach(variable IN ITEMS ${name}_DIR ${upper}_DIR)
    if(${variable} AND NOT "${${variable}}" MATCHES "-NOTFOUND$" AND IS_ABSOLUTE "${${variable}}"
        AND NOT "${${variable}}" STREQUAL "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}")
      set(${out} "${${variable}}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(candidates "")
  foreach(target IN LISTS ARGN)
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    set(properties IMPORTED_LOCATION INTERFACE_INCLUDE_DIRECTORIES)
    foreach(config IN LISTS configs)
      string(TOUPPER "${config}" config)
      list(APPEND properties IMPORTED_LOCATION_${config})
    endforeach()
    foreach(property IN LISTS properties)
      get_target_property(values "${target}" ${property})
      if(values)
        _mud_plain_paths(paths "${values}")
        list(APPEND candidates ${paths})
      endif()
    endforeach()
  endforeach()
  foreach(variable IN ITEMS ${name}_INCLUDE_DIRS ${upper}_INCLUDE_DIRS ${name}_INCLUDE_DIR
      ${upper}_INCLUDE_DIR ${name}_LIBRARIES ${upper}_LIBRARIES ${name}_LIBRARY ${upper}_LIBRARY
      ${name}_EXECUTABLE ${upper}_EXECUTABLE)
    _mud_plain_paths(paths "${${variable}}")
    list(APPEND candidates ${paths})
  endforeach()
  if(candidates)
    list(GET candidates 0 first)
    set(${out} "${first}" PARENT_SCOPE)
  endif()
endfunction()

# --- find_package -----------------------------------------------------------------------------

# The index in MUD_NAMES_LOWER of the known name that answers a lookup of `name`: its own, else the
# first known one of ARGN, the names after its NAMES (find_package(QT NAMES Qt6 Qt5)); or -1.
function(_mud_known_name out name)
  foreach(n IN LISTS name ARGN)
    string(TOLOWER "${n}" lower)
    list(FIND MUD_NAMES_LOWER "${lower}" k)
    if(k GREATER -1)
      break()
    endif()
  endforeach()
  set(${out} ${k} PARENT_SCOPE)
endfunction()

# The first half of find_package(<name> ARGN): decides the answer, logs the lookup and, when CMake
# is to search, sets in the caller's scope what the search needs: `_mud_search`, whether CMake
# is to search, and then `_mud_lookup` and `_mud_args`, the name and arguments of the search, and
# `_mud_policies`, those it runs under: the `hook`'s, the `caller`'s, or the caller's with the
# `roots` heeded (<Name>_ROOT).
function(_mud_find_begin name)
  _mud_state()
  _mud_check_name("${name}" "find_package name")
  _mud_keyword_values(names NAMES ${ARGN})
  _mud_keyword_values(configs CONFIGS ${ARGN})
  foreach(n IN LISTS names configs)
    _mud_check_name("${n}" "find_package(${name}) name")
  endforeach()
  set(from "${CMAKE_CURRENT_LIST_FILE}")
  set(by_mud FALSE)
  if(_mud_from_hook)
    set(from "${CMAKE_CURRENT_FUNCTION_LIST_FILE}")
    set(by_mud TRUE)
    set(_mud_from_hook "" PARENT_SCOPE)
  elseif(NOT "${_mud_included_from}" STREQUAL "")
    # include(Find<name>): the file that included it.
    set(from "${_mud_included_from}")
    set(_mud_included_from "" PARENT_SCOPE)
  endif()
  # mud's own lookups: those the hook makes, and those of the mud-deps.cmake mud writes, which
  # loads a project's dependencies before its own CMake runs.
  get_filename_component(from_name "${from}" NAME)
  get_filename_component(parent_name "${CMAKE_PARENT_LIST_FILE}" NAME)
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  if(from_name STREQUAL "mud-deps.cmake")
    set(by_mud TRUE)
  elseif(parent_name STREQUAL "mud-deps.cmake" AND NOT depth GREATER 0)
    # Through a file that vcpkg's find_package includes for the name.
    set(from "${CMAKE_PARENT_LIST_FILE}")
    set(by_mud TRUE)
  endif()
  set(required FALSE)
  # CMAKE_REQUIRE_FIND_PACKAGE_<Name> makes the lookup REQUIRED, as CMake treats it: a package's
  # options use it to make an optional lookup of a dependency it needs required (minizip's zlib).
  if("REQUIRED" IN_LIST ARGN OR CMAKE_REQUIRE_FIND_PACKAGE_${name})
    set(required TRUE)
  endif()
  set(quiet FALSE)
  if("QUIET" IN_LIST ARGN)
    set(quiet TRUE)
  endif()
  _mud_mode(mode ${ARGN})
  set(version "")
  if(ARGC GREATER 1)
    _mud_decode(first "${ARGV1}")
    if(first MATCHES "^[0-9]")
      set(version "${first}")
    endif()
  endif()
  # Required components: those after COMPONENTS, and those after REQUIRED.
  _mud_keyword_items(components COMPONENTS ${ARGN})
  _mud_keyword_items(required_components REQUIRED ${ARGN})
  list(APPEND components ${required_components})

  string(TOLOWER "${name}" lower)
  _mud_known_name(k "${name}" ${names})
  # The answer the log records, when it is not `answer`: a project's own Find module that finds
  # programs only is answered as the library's module is, and recorded as a tool.
  set(logged "")
  set(extra_tool FALSE)
  # A system allowlist name compared without regard to case: a library that ships its own Find
  # module spells the package its own way (SFML's FindUDev for `udev`).
  set(system "")
  foreach(allowed IN LISTS MUD_SYSTEM_ALLOWLIST)
    string(TOLOWER "${allowed}" allowed_lower)
    if(allowed_lower STREQUAL lower)
      set(system "${allowed}")
    endif()
  endforeach()
  get_property(open GLOBAL PROPERTY _MUD_STATE_MUD_OPEN)
  if(open AND k GREATER -1 AND NOT by_mud AND NOT mode STREQUAL "config")
    list(GET MUD_NAME_PKG ${k} pkg)
    _mud_own_copy(own_copy "${name}" ${MUD_PKG_${pkg}_ROOTS})
    if(own_copy)
      set(k -1)
    endif()
  endif()
  # CPM.cmake looks a package up before it declares it, because mud asks it to. The project has the
  # library through FetchContent, whose targets every folder sees, by their short names too
  # (NotepadNext links QSimpleUpdater beside the folder that adds it), so what it declares is
  # answered there.
  if(NOT open AND k GREATER -1 AND depth EQUAL 0 AND "${CPM_ARGS_NAME}" STREQUAL "${name}")
    list(GET MUD_NAME_PKG ${k} pkg)
    if(MUD_PKG_${pkg}_DECLARED)
      set(k -1)
    endif()
  endif()
  if(k GREATER -1)
    set(answer "store")
  elseif(NOT system STREQUAL "")
    set(answer "system")
  else()
    # A build tool left to the machine is searched with the user's PATH (Homebrew's bison).
    # Not PkgConfig: its program is mud's choice, and pkg-config-from-machine leaves modules.
    _mud_machine_name(machine "${name}")
    if(name STREQUAL "PkgConfig" OR lower IN_LIST MUD_LEFT_OUT)
      set(machine FALSE)
    endif()
    if(NOT machine AND name IN_LIST MUD_TOOL_ALLOWLIST)
      set(answer "tool")
      # A dependency's build: a tool that only makes extras (documentation, bindings) is found
      # when the library requires it, and never because this machine happens to have it.
      if(NOT required AND name IN_LIST MUD_TOOLS_WHEN_REQUIRED)
        set(answer "not-found")
        set(extra_tool TRUE)
      endif()
    else()
      set(answer "not-found")
    endif()
  endif()
  if(answer STREQUAL "not-found" AND machine)
    set(answer "machine")
  elseif(answer STREQUAL "not-found" AND NOT extra_tool)
    set(own FALSE)
    set(own_entry -1)
    # A name that means a mud package is the store's to answer: the library's own Find module
    # for it would search the machine.
    if(NOT mode STREQUAL "config" AND NOT lower IN_LIST MUD_PACKAGE_NAMES_LOWER
        AND NOT lower IN_LIST MUD_LEFT_OUT)
      _mud_library_module(own module_dirs "${name}")
    endif()
    # A copy the project builds and has named to CMake's own module (dolphin's zlib, which its
    # libspng looks up): the module takes it, and searches for nothing.
    if(MUD_PROJECT AND NOT own AND NOT mode STREQUAL "config"
        AND EXISTS "${CMAKE_ROOT}/Modules/Find${name}.cmake")
      _mud_own_copy(own "${name}")
      set(module_dirs "${CMAKE_ROOT}/Modules")
    endif()
    if(own)
      set(answer "library")
      _mud_program_module(program_only "${name}" ${module_dirs})
      if(program_only)
        set(logged "tool")
      endif()
    elseif(NOT mode STREQUAL "module")
      _mud_library_config(own_dirs own_entry "${name}" ${ARGN})
      if(own_dirs)
        set(answer "library")
      endif()
    endif()
  endif()

  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  set(lookup "${name}")
  set(args "${ARGN}")
  set(search TRUE)
  if(answer STREQUAL "store")
    get_property(outside GLOBAL PROPERTY _MUD_OUTSIDE_${k})
  endif()
  if(answer STREQUAL "store" AND outside)
    _mud_begin(find_package "${name}" store-rejected ${required} ${quiet} "${mode}" "${version}" "" "" "${from}" ${components})
    _mud_add_names(${names})
    _mud_write_stubs("${name}" "mud: ${outside}" ${ARGN})
    _mud_finish(targets store-rejected FALSE "${outside}")
    set(search FALSE)
  elseif(answer STREQUAL "store")
    # Until the search says otherwise: a REQUIRED search the store's copy fails stops the
    # configure inside it.
    _mud_begin(find_package "${name}" store-rejected ${required} ${quiet} "${mode}" "${version}" "" "" "${from}" ${components})
    _mud_add_names(${names})
    _mud_log_start()
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_KNOWN ${k})
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS "${ARGN}")
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_BY_MUD ${by_mud})
    list(GET MUD_NAME_PKG ${k} pkg)
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PKG ${pkg})
    _mud_store_lookup(lookup args module own_module "${name}" ${k} ${ARGN})
    if(MUD_PROJECT AND NOT own_module)
      _mud_cached_modules(modules)
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULES "${modules}")
    endif()
    _mud_load_threads()
    # The entry's own config file names its dependencies' targets, which must exist first. A Find
    # module of the library's makes its targets from the files it finds, and may define a
    # dependency's itself (SFML's FindVorbis defines Ogg::ogg), which loading it first would break.
    if(NOT own_module)
      _mud_load_closure(${pkg})
    endif()
    if(NOT module)
      _mud_entry_module_path(module_path ${pkg})
      if(NOT "${module_path}" STREQUAL "${CMAKE_MODULE_PATH}")
        set(CMAKE_MODULE_PATH "${module_path}" PARENT_SCOPE)
      endif()
    endif()
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_OWN_MODULE ${own_module})
    _mud_point_at_store("${name}" ${k} PARENT_SCOPE ${ARGN})
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_LOOKUP "${lookup}")
    set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE ${module})
    _mud_roots_save(_MUD_FRAME_SAVED_${depth})
    # A module of the project's may look for more than the store's library, and that is this
    # machine's. One that a library of the store brings for its own package (libzip's Findzstd)
    # looks for what that library was built against.
    set(free FALSE)
    if(MUD_OPEN AND own_module)
      set(free TRUE)
      list(LENGTH MUD_PACKAGES p)
      while(p GREATER 0 AND free)
        math(EXPR p "${p} - 1")
        _mud_path_under(of_store "${from}" ${MUD_PKG_${p}_ROOTS})
        if(of_store)
          set(free FALSE)
        endif()
      endwhile()
    endif()
    if(free)
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_FREE TRUE)
      get_property(confined GLOBAL PROPERTY _MUD_CONFINED)
      if(confined GREATER 0)
        _mud_roots_load(_MUD_LIBRARY_ROOTS)
      endif()
    else()
      _mud_confine_enter()
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_CONFINES TRUE)
      set(CMAKE_FIND_ROOT_PATH "${MUD_PKG_${pkg}_ROOTS}" PARENT_SCOPE)
      foreach(kind INCLUDE LIBRARY PACKAGE)
        set(CMAKE_FIND_ROOT_PATH_MODE_${kind} ONLY PARENT_SCOPE)
      endforeach()
    endif()
    _mud_store_suffixes(suffixes)
    set(CMAKE_FIND_LIBRARY_SUFFIXES "${suffixes}" PARENT_SCOPE)
    if(module)
      string(TOUPPER "${name}" upper)
      set(file "")
      if(NOT own_module)
        set(file "${CMAKE_ROOT}/Modules/Find${lookup}.cmake")
      endif()
      _mud_forget_outside(forgotten "${MUD_PKG_${pkg}_ROOTS}" "${file}" "${name}" "${upper}"
        "${lookup}")
      foreach(variable IN LISTS forgotten)
        unset(${variable} PARENT_SCOPE)
      endforeach()
      if(own_module AND MUD_PROJECT)
        _mud_forget_left(forgotten "${lookup}")
        foreach(variable IN LISTS forgotten)
          unset(${variable} PARENT_SCOPE)
        endforeach()
      endif()
      # CMake's FindOpenSSL looks nowhere but in OPENSSL_ROOT_DIR where that is set: by the project,
      # by the user, for Homebrew's, or by vcpkg. For this lookup it is the entry.
      if(NOT own_module)
        set(root_dirs "${name}_ROOT_DIR" "${upper}_ROOT_DIR" "${lookup}_ROOT_DIR")
        list(REMOVE_DUPLICATES root_dirs)
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS "")
        foreach(variable IN LISTS root_dirs)
          if(DEFINED ${variable})
            set_property(GLOBAL APPEND PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS "${variable}")
            set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIR_${variable} "${${variable}}")
          endif()
        endforeach()
        if(DEFINED ENV{${upper}_ROOT_DIR} AND NOT DEFINED ${upper}_ROOT_DIR)
          set_property(GLOBAL APPEND PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS "${upper}_ROOT_DIR=")
        endif()
        get_property(set_dirs GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS)
        foreach(variable IN LISTS set_dirs)
          string(REPLACE "=" "" variable "${variable}")
          set(${variable} "${MUD_PKG_${pkg}_PREFIX}" PARENT_SCOPE)
        endforeach()
      endif()
    endif()
  elseif(answer STREQUAL "not-found")
    _mud_begin(find_package "${name}" not-found ${required} ${quiet} "${mode}" "${version}" "" "" "${from}" ${components})
    _mud_add_names(${names})
    _mud_write_stubs("${name}" "mud: package ${name} is not a dependency of this build" ${ARGN})
    # CMake reads <name>_DIR before the redirects folder: one a lookup left to the machine set
    # (a nested lookup of a from-machine package), or the user gave, would find the machine's.
    if(DEFINED ${name}_DIR AND NOT "${${name}_DIR}" STREQUAL "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}")
      set(${name}_DIR "${CMAKE_FIND_PACKAGE_REDIRECTS_DIR}" PARENT_SCOPE)
    endif()
    # CMake takes a <name>_FOUND left true by an earlier lookup in this scope as the provider's
    # answer.
    set(${name}_FOUND FALSE PARENT_SCOPE)
    _mud_finish(targets not-found FALSE)
    set(search FALSE)
  else()
    if(logged STREQUAL "")
      set(logged "${answer}")
    endif()
    _mud_begin(find_package "${name}" ${logged} ${required} ${quiet} "${mode}" "${version}" "" "" "${from}" ${components})
    _mud_add_names(${names})
    _mud_log_start()
    # A stub left by an earlier refusal of the name would win over what CMake's search finds.
    _mud_remove_stubs("${name}" ${ARGN})
    # Without a Find module of the caller's spelling, the allowlist's spelling is searched for, so
    # that a file system that ignores case does not decide it.
    if(answer STREQUAL "system" AND NOT name STREQUAL system AND NOT mode STREQUAL "config")
      _mud_has_find_module(own_spelling "${name}")
      if(NOT own_spelling)
        set(lookup "${system}")
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_LOOKUP "${lookup}")
      endif()
    endif()
    if(answer STREQUAL "machine" OR (answer STREQUAL "system" AND system IN_LIST MUD_SYSTEM_MACHINE))
      # CMake's own search, as without mud: the toolchain file's restrictions are off and the
      # user's search variables are in the environment, for this lookup and those nested in it.
      # So is a platform package whose library is the machine's driver or SDK (Vulkan).
      _mud_vars_save(_MUD_FRAME_OPEN_${depth} _MUD_OPEN_VARIABLES)
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_OPENS TRUE)
      get_property(open_variables GLOBAL PROPERTY _MUD_OPEN_VARIABLES)
      foreach(variable IN LISTS open_variables)
        unset(${variable} PARENT_SCOPE)
      endforeach()
      if(MUD_MACHINE_PKG_CONFIG)
        set(PKG_CONFIG_EXECUTABLE "${MUD_MACHINE_PKG_CONFIG}" PARENT_SCOPE)
      endif()
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS "${ARGN}")
      _mud_machine_env_enter()
    endif()
    # A dependency on Windows, whose find_program searches Visual Studio's folders only: a tool the
    # library requires is looked for in the user's PATH too.
    if(logged STREQUAL "tool" AND required AND NOT "${MUD_PROGRAM_FOLDERS}" STREQUAL "")
      _mud_vars_save(_MUD_FRAME_PROGRAMS_${depth} _MUD_PROGRAM_VARIABLES)
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PROGRAMS TRUE)
      set(CMAKE_SYSTEM_PROGRAM_PATH "${MUD_PROGRAM_FOLDERS}" PARENT_SCOPE)
    endif()
    if(answer STREQUAL "library" AND own)
      # Its own Find module, or one a store entry being loaded installed, and never a config file
      # on the machine: CMAKE_MODULE_PATH is kept to the folders of that tree for the lookup, so
      # that no other Find<name>.cmake runs.
      if(NOT "MODULE" IN_LIST args)
        list(APPEND args MODULE)
      endif()
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SAVED TRUE)
      if(DEFINED CMAKE_MODULE_PATH)
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SET TRUE)
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH "${CMAKE_MODULE_PATH}")
      else()
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SET FALSE)
        set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH "")
      endif()
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SEARCHED "${module_dirs}")
      set(CMAKE_MODULE_PATH "${module_dirs}" PARENT_SCOPE)
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS "${ARGN}")
    elseif(answer STREQUAL "library")
      # Its own config file, searched for in the folders of its trees that hold it and nowhere
      # else, those not re-rooted.
      _mud_without(args "HINTS;PATHS;PATH_SUFFIXES;CMAKE_FIND_ROOT_PATH_BOTH;ONLY_CMAKE_FIND_ROOT_PATH;NO_DEFAULT_PATH;NO_CMAKE_FIND_ROOT_PATH;CONFIG;NO_MODULE" ${args})
      list(APPEND args CONFIG NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH PATHS)
      foreach(dir IN LISTS own_dirs)
        _mud_encode(dir "${dir}")
        list(APPEND args "${dir}")
      endforeach()
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS "${ARGN}")
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_STUB_UNFOUND TRUE)
      # A config file of a store entry's: part of loading that entry, checked as its answers are.
      set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PKG ${own_entry})
    endif()
    # Nested in a lookup answered from the store, the machine is searched as the library asked
    # for an allowlisted package or its own config file; its own Find module, and a store
    # entry's config file, stay confined. But a Find module that found the package when the entry
    # being loaded was built searches as it did then: what the entry took from the platform
    # (Qt's XKB, from /usr) is there to be found again.
    get_property(confined GLOBAL PROPERTY _MUD_CONFINED)
    set(stays FALSE)
    if(answer STREQUAL "library" AND (own OR own_entry GREATER -1))
      set(stays TRUE)
      _mud_loading_entries(entries)
      foreach(p IN LISTS entries)
        if(own AND lower IN_LIST MUD_PKG_${p}_OWN_LOOKUPS)
          set(stays FALSE)
        endif()
      endforeach()
    endif()
    if(confined GREATER 0 AND NOT stays)
      _mud_roots_save(_MUD_FRAME_SAVED_${depth})
      _mud_roots_load(_MUD_LIBRARY_ROOTS)
    endif()
  endif()
  # A Find module or config file runs under the policies of the lookup, as without mud. Those of a
  # store entry's own files are the hook's, under which target discovery loaded them; a Find module
  # of the library's own that answers from the store has to heed the <Name>_ROOT that points at it.
  set(policies caller)
  if(answer STREQUAL "store")
    set(policies hook)
    if(own_module)
      set(policies roots)
    endif()
  endif()
  set(_mud_policies ${policies} PARENT_SCOPE)
  set(_mud_search ${search} PARENT_SCOPE)
  set(_mud_lookup "${lookup}" PARENT_SCOPE)
  set(_mud_args "${args}" PARENT_SCOPE)
endfunction()

# Ends CMake's search for `name` after a Find module that left <Name>_FOUND not true, as the module
# left it: CMake goes on with its own search then, and would run the module a second time. That
# search finds a module of the hook's first, which only gives CMAKE_MODULE_PATH the value `path`
# again and notes that the search has ended (_mud_continued). For _mud_find_end, whose caller's
# scope it sets.
macro(_mud_end_search name path)
  set(_mud_text "unset(CMAKE_MODULE_PATH)\n")
  if(NOT "${path}" STREQUAL "")
    _mud_quoted(_mud_text "${path}")
    set(_mud_text "set(CMAKE_MODULE_PATH ${_mud_text})\n")
  endif()
  if(CMAKE_FIND_PACKAGE_PREFER_CONFIG)
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG FALSE PARENT_SCOPE)
    string(APPEND _mud_text "set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)\n")
  endif()
  string(APPEND _mud_text "set_property(GLOBAL PROPERTY _MUD_CONTINUED \"\")\n")
  file(WRITE "${MUD_HOOK_DIR}/once/Find${name}.cmake" "${_mud_text}")
  set(CMAKE_MODULE_PATH "${MUD_HOOK_DIR}/once" ${path} PARENT_SCOPE)
endmacro()

# The second half, after CMake's own search: what the library saw, and "not found" for a store
# name the store's copy did not satisfy or that reached outside the store, so that CMake's
# search does not go on to the machine.
function(_mud_find_end name)
  _mud_state()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  get_property(index GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD)
  get_property(answer GLOBAL PROPERTY _MUD_REQUEST_${index}_ANSWER)
  get_property(lookup GLOBAL PROPERTY _MUD_FRAME_${depth}_LOOKUP)

  # Looked up under the entry's spelling: the results under the caller's.
  if(NOT lookup STREQUAL name)
    string(LENGTH "${lookup}_" length)
    get_cmake_property(variables VARIABLES)
    # Filtered by one command: a project has thousands of variables.
    string(REGEX REPLACE "[.+]" "[\\0]" pattern "${lookup}")
    list(FILTER variables INCLUDE REGEX "^${pattern}_")
    foreach(variable IN LISTS variables)
      string(SUBSTRING "${variable}" ${length} -1 tail)
      set("${name}_${tail}" "${${variable}}")
      set("${name}_${tail}" "${${variable}}" PARENT_SCOPE)
    endforeach()
  endif()

  string(TOUPPER "${name}" upper)
  set(found FALSE)
  # A Find module that says nothing found the package, as for CMake: only a <Name>_FOUND set to
  # false says that it did not (mongo-c-driver's FindUtf8Proc.cmake only makes a target).
  set(silent FALSE)
  if(${name}_FOUND OR ${upper}_FOUND)
    set(found TRUE)
  elseif(NOT DEFINED ${name}_FOUND AND NOT DEFINED ${upper}_FOUND)
    set(found TRUE)
    set(silent TRUE)
  endif()
  get_property(library_module GLOBAL PROPERTY _MUD_FRAME_${depth}_OWN_MODULE)
  # What its config file or Find module says of why: the first line.
  set(message "")
  if(NOT found)
    foreach(n IN ITEMS "${lookup}" "${name}")
      if(message STREQUAL "" AND NOT "${${n}_NOT_FOUND_MESSAGE}" STREQUAL "")
        string(STRIP "${${n}_NOT_FOUND_MESSAGE}" message)
        string(REGEX REPLACE "[ \t\r]*\n.*$" "" message "${message}")
        string(REGEX REPLACE "[.]$" "" message "${message}")
      endif()
    endforeach()
    set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_MESSAGE "${message}")
  endif()
  set(reason "")
  if(answer STREQUAL "store-rejected")
    get_property(k GLOBAL PROPERTY _MUD_FRAME_${depth}_KNOWN)
    list(GET MUD_NAME_PKG ${k} pkg)
    set(copy "the store's copy of ${MUD_PKG_${pkg}_NAME}")
    get_property(module GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE)
    if(MUD_PROJECT AND NOT library_module)
      _mud_note_library_modules(${depth} ${pkg})
    endif()
    if(found)
      _mud_frame_targets(own created ${depth})
      get_property(free GLOBAL PROPERTY _MUD_FRAME_${depth}_FREE)
      if(free)
        # What else the module found is the machine's to give; mud tells after the build when the
        # library itself is the machine's.
        set(outside "")
      else()
        _mud_outside(outside "${MUD_PKG_${pkg}_ROOTS}" "${name}" "${module}" ${own})
      endif()
      if(outside STREQUAL "")
        set(answer "store")
        if(NOT DEFINED ${name}_FOUND AND NOT (silent AND library_module))
          # Set by a Find module that sets only <NAME>_FOUND: CMake checks <Name>_FOUND. One the
          # module set false stays false, as CMake leaves it: userver's Findre2 has
          # find_package_handle_standard_args set both, then turns <Name>_FOUND off when the
          # version is too old, and goes on to its own copy when it reads it off. Nor is one set
          # that a module of the library's leaves alone: many set it only when they find something.
          set(${name}_FOUND TRUE PARENT_SCOPE)
          set(silent FALSE)
        endif()
      else()
        set(found FALSE)
        set(silent FALSE)
        foreach(n IN ITEMS "${name}" "${upper}" "${lookup}")
          set(${n}_FOUND FALSE PARENT_SCOPE)
        endforeach()
        set(reason "${copy} does not provide ${name}: ${outside}")
        # The targets stay defined, so a later lookup that finds them is refused unseen.
        set_property(GLOBAL PROPERTY _MUD_OUTSIDE_${k} "${reason}")
      endif()
    else()
      get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
      _mud_decode_list(args ${args})
      string(JOIN " " call "${name}" ${args})
      set(reason "${copy} does not satisfy find_package(${call})")
      if(NOT message STREQUAL "")
        string(APPEND reason ": ${message}")
      endif()
    endif()
    if(NOT found)
      get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
      _mud_write_stubs("${name}" "mud: ${reason}" ${args})
    endif()
  endif()

  # A config file of a store entry's answered it: its targets stay inside the entry's prefix and
  # its dependencies' prefixes, as the entry's own answers do.
  get_property(entry GLOBAL PROPERTY _MUD_FRAME_${depth}_PKG)
  if(answer STREQUAL "library" AND entry GREATER -1 AND found)
    _mud_frame_targets(own created ${depth})
    _mud_outside(outside "${MUD_PKG_${entry}_ROOTS}" "${name}" FALSE ${own})
    if(NOT outside STREQUAL "")
      set(found FALSE)
      foreach(n IN ITEMS "${name}" "${upper}")
        set(${n}_FOUND FALSE PARENT_SCOPE)
      endforeach()
      set(reason "the store's copy of ${MUD_PKG_${entry}_NAME} does not provide ${name}: ${outside}")
    endif()
  endif()

  # The library's own config files did not answer it: "not found", so that CMake, which goes on
  # with its own search when a provider finds nothing, does not reach the machine.
  get_property(stub GLOBAL PROPERTY _MUD_FRAME_${depth}_STUB_UNFOUND)
  if(stub AND NOT found)
    get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
    if(reason STREQUAL "")
      _mud_write_stubs("${name}" "mud: package ${name} is not a dependency of this build" ${args})
    else()
      _mud_write_stubs("${name}" "mud: ${reason}" ${args})
    endif()
  endif()

  # Its own Find module ran. A REQUIRED lookup it let through is one the project goes on from,
  # whatever <Name>_FOUND says: a Find module alone decides whether it fails.
  get_property(own_module GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SAVED)
  if(own_module AND NOT found)
    get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
    if("REQUIRED" IN_LIST args)
      set(found TRUE)
    endif()
  endif()

  get_property(saved GLOBAL PROPERTY _MUD_FRAME_SAVED_${depth})
  if(saved)
    _mud_roots_load(_MUD_FRAME_SAVED_${depth})
  endif()
  get_property(module_path_saved GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SAVED)
  if(module_path_saved)
    get_property(module_path_set GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SET)
    get_property(module_path GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH)
    get_property(searched GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE_PATH_SEARCHED)
    if(NOT "${CMAKE_MODULE_PATH}" STREQUAL "${searched}")
      set(module_path_set TRUE)
      _mud_module_path_after(module_path "${module_path}" "${searched}")
    endif()
    if(${name}_FOUND)
      if(module_path_set)
        set(CMAKE_MODULE_PATH "${module_path}" PARENT_SCOPE)
      else()
        unset(CMAKE_MODULE_PATH PARENT_SCOPE)
      endif()
    else()
      _mud_end_search("${name}" "${module_path}")
    endif()
  elseif(silent)
    _mud_end_search("${name}" "${CMAKE_MODULE_PATH}")
  endif()
  get_property(confines GLOBAL PROPERTY _MUD_FRAME_${depth}_CONFINES)
  if(confines)
    _mud_confine_leave()
  endif()
  get_property(root_dirs GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS)
  foreach(variable IN LISTS root_dirs)
    if(variable MATCHES "^(.+)=$") # it was set in the environment alone
      unset(${CMAKE_MATCH_1} PARENT_SCOPE)
    else()
      get_property(value GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIR_${variable})
      set(${variable} "${value}" PARENT_SCOPE)
    endif()
  endforeach()
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_ROOT_DIRS "")
  get_property(programs GLOBAL PROPERTY _MUD_FRAME_${depth}_PROGRAMS)
  if(programs)
    _mud_vars_load(_MUD_FRAME_PROGRAMS_${depth} _MUD_PROGRAM_VARIABLES)
  endif()
  get_property(opens GLOBAL PROPERTY _MUD_FRAME_${depth}_OPENS)
  if(opens)
    if(found)
      _mud_frame_targets(own created ${depth})
      _mud_where(where "${name}" ${own})
      get_property(index GLOBAL PROPERTY _MUD_FRAME_${depth}_RECORD)
      set_property(GLOBAL PROPERTY _MUD_REQUEST_${index}_WHERE "${where}")
    else()
      # After a Find module the lookup ends as the module left it, as without mud; else as "not
      # found".
      get_property(args GLOBAL PROPERTY _MUD_FRAME_${depth}_ARGS)
      _mud_mode(mode ${args})
      set(module "")
      if(NOT mode STREQUAL "config")
        foreach(dir IN LISTS CMAKE_MODULE_PATH ITEMS "${CMAKE_ROOT}/Modules")
          if(module STREQUAL "" AND EXISTS "${dir}/Find${name}.cmake")
            set(module "${dir}/Find${name}.cmake")
          endif()
        endforeach()
      endif()
      if(module STREQUAL "")
        if(answer STREQUAL "system")
          set(why "mud: ${name} is not found on this machine; it is the platform's: its graphics driver's, or its SDK's")
        else()
          set(why "mud: package ${name} is in [cmake] from-machine, and CMake's search did not find it on this machine")
        endif()
        _mud_write_stubs("${name}" "${why}" ${args})
      else()
        _mud_end_search("${name}" "${CMAKE_MODULE_PATH}")
        # A REQUIRED lookup the module let through is one the project goes on from.
        if("REQUIRED" IN_LIST args)
          set(found TRUE)
        endif()
      endif()
    endif()
    _mud_vars_load(_MUD_FRAME_OPEN_${depth} _MUD_OPEN_VARIABLES)
    _mud_machine_env_leave()
  endif()
  # The entry's `aliases`, however the library or project asked for it, as part of what the
  # lookup created. Not for mud's own lookups: their names are not the project's.
  get_property(by_mud GLOBAL PROPERTY _MUD_FRAME_${depth}_BY_MUD)
  if(answer STREQUAL "store" AND NOT by_mud)
    _mud_define_aliases(${pkg} LINKED)
  endif()
  _mud_finish(targets "${answer}" ${found} "${reason}")
  if(answer STREQUAL "library" AND entry GREATER -1 AND found AND MUD_PROJECT)
    _mud_name_target_files(${entry} ${targets})
  endif()
  if(answer STREQUAL "store")
    _mud_host_programs(${pkg} ${targets})
    _mud_note_module_folders(${pkg})
    set_property(DIRECTORY APPEND PROPERTY _MUD_STORE_TARGETS ${targets})
    set_property(GLOBAL APPEND PROPERTY _MUD_PKG_${pkg}_TARGETS ${targets})
    if(MUD_PROJECT AND library_module AND targets)
      _mud_link_needs(${targets})
    endif()
    get_property(by_module GLOBAL PROPERTY _MUD_FRAME_${depth}_MODULE)
    if(MUD_PROJECT AND by_module AND targets)
      _mud_static_definitions(definitions ${pkg})
      # The module knows the library's files, and not what a static one needs: FindLibArchive's
      # target links neither bzip2 nor lz4. Those are the libraries the entry was built against.
      set(needs "")
      if(NOT library_module)
        foreach(dep IN LISTS MUD_PKG_${pkg}_BUILT_AGAINST)
          _mud_known_name(k "${dep}")
          if(k GREATER -1)
            list(GET MUD_NAME_PKG ${k} p)
            foreach(t IN LISTS MUD_PKG_${p}_LINK)
              if(TARGET "${t}")
                list(APPEND needs "$<LINK_ONLY:${t}>")
              endif()
            endforeach()
          endif()
        endforeach()
        list(REMOVE_DUPLICATES needs)
      endif()
      foreach(target IN LISTS targets)
        get_target_property(type "${target}" TYPE)
        get_target_property(aliased "${target}" ALIASED_TARGET)
        if(definitions AND NOT type STREQUAL "EXECUTABLE" AND NOT aliased)
          set_property(TARGET "${target}" APPEND PROPERTY INTERFACE_COMPILE_DEFINITIONS
            ${definitions})
        endif()
        if(needs AND NOT type STREQUAL "EXECUTABLE" AND NOT aliased)
          set_property(TARGET "${target}" APPEND PROPERTY INTERFACE_LINK_LIBRARIES ${needs})
        endif()
      endforeach()
    endif()
    _mud_define_linked_short_names(${targets})
    # What a Find module of the project's own makes is the project's to say.
    if(MUD_PROJECT AND NOT library_module)
      _mud_name_target_files(${pkg} ${targets})
      foreach(n IN ITEMS "${name}" "${upper}")
        foreach(ending IN ITEMS LIBRARIES LIBRARY LIBS)
          if(${n}_${ending})
            _mud_name_files(files "${${n}_${ending}}" "" ${MUD_PKG_${pkg}_ROOTS})
            if(NOT files STREQUAL "${${n}_${ending}}")
              set(${n}_${ending} "${files}" PARENT_SCOPE)
            endif()
          endif()
        endforeach()
      endforeach()
    endif()
    # Include folders that the package set only as variables, recorded when it was installed.
    include("${MUD_PKG_${pkg}_PREFIX}/lib/cmake/mud-generated/mud-includes.cmake" OPTIONAL)
    # The variables CMake's Find modules set, where the answer did not: a library's own Find
    # module sets those the library reads. Not for mud's own lookups, which would set them
    # before the project's Find module runs.
    if(NOT library_module AND NOT by_mud)
      _mud_result_variables("${name}" ${pkg})
    endif()
  endif()
endfunction()

# The imported programs in ARGN of store entry `pkg`, as those of its entry for this machine: they
# are for commands of the build. One that entry does not have stays.
function(_mud_host_programs pkg)
  if("${MUD_PKG_${pkg}_HOST_PREFIX}" STREQUAL "")
    return()
  endif()
  set(prefix "${MUD_PKG_${pkg}_PREFIX}")
  set(ending "")
  if(CMAKE_HOST_WIN32)
    set(ending ".exe")
  endif()
  foreach(target IN LISTS ARGN)
    get_target_property(type "${target}" TYPE)
    get_target_property(aliased "${target}" ALIASED_TARGET)
    if(aliased OR NOT type STREQUAL "EXECUTABLE")
      continue()
    endif()
    set(properties IMPORTED_LOCATION)
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    foreach(config IN LISTS configs)
      if(config)
        string(TOUPPER "${config}" config)
        list(APPEND properties "IMPORTED_LOCATION_${config}")
      endif()
    endforeach()
    foreach(property IN LISTS properties)
      get_target_property(file "${target}" ${property})
      if(NOT file)
        continue()
      endif()
      cmake_path(IS_PREFIX prefix "${file}" NORMALIZE inside)
      if(inside)
        cmake_path(RELATIVE_PATH file BASE_DIRECTORY "${prefix}")
        if(NOT "${CMAKE_EXECUTABLE_SUFFIX}" STREQUAL "")
          string(LENGTH "${file}" length)
          string(LENGTH "${CMAKE_EXECUTABLE_SUFFIX}" suffix)
          math(EXPR length "${length} - ${suffix}")
          if(length GREATER 0)
            string(SUBSTRING "${file}" ${length} -1 last)
            if(last STREQUAL CMAKE_EXECUTABLE_SUFFIX)
              string(SUBSTRING "${file}" 0 ${length} file)
            endif()
          endif()
        endif()
        set(file "${MUD_PKG_${pkg}_HOST_PREFIX}/${file}${ending}")
        if(EXISTS "${file}")
          set_property(TARGET "${target}" PROPERTY ${property} "${file}")
        endif()
      endif()
    endforeach()
  endforeach()
endfunction()

# --- FetchContent -----------------------------------------------------------------------------

# `url` without a user name and password, as mud pins, compares and shows it (manifest.md,
# "Credentials"); the user name of an ssh URL is no secret and stays.
function(_mud_without_credentials out url)
  set(authority "[^/\\\\?#]*")
  if("${url}" MATCHES "^([A-Za-z0-9.-]*\\+)?[Ss][Ss][Hh]://")
    string(REGEX REPLACE "^([^:]*://[^:/\\\\?#]*)${authority}@" "\\1@" url "${url}")
  else()
    string(REGEX REPLACE "^([A-Za-z0-9+.-]+://)${authority}@" "\\1" url "${url}")
  endif()
  set(${out} "${url}" PARENT_SCOPE)
endfunction()

# The key a URL is compared by (index.md, "URL normalisation").
function(_mud_normalize_url out url)
  string(TOLOWER "${url}" u)
  if(u MATCHES "^/")
    set(u "file://${u}")
  elseif(u MATCHES "^[a-z]:[/\\]")
    set(u "file:///${u}")
  endif()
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
  # An archive on a host that is not a code forge keeps its whole path.
  if(NOT u MATCHES "^(github\\.com|gitlab\\.com|bitbucket\\.org|codeberg\\.org|gitlab\\.[^/]*)/"
     AND u MATCHES "^[^/]+/.*\\.(tar|tar\\.gz|tgz|tar\\.bz2|tar\\.xz|tar\\.zst|zip)$")
    set(${out} "${u}" PARENT_SCOPE)
    return()
  endif()
  if(u MATCHES "^([^/]*/[^/]*/[^/]*)")
    set(u "${CMAKE_MATCH_1}")
  endif()
  string(REGEX REPLACE "\\.git$" "" u "${u}")
  set(${out} "${u}" PARENT_SCOPE)
endfunction()

# What a tag or branch starts with, by which packages that share a repository are told apart
# (index.md, "Shared repositories"): the text before its first digit. Empty for a commit.
function(_mud_ref_prefix out ref)
  string(LENGTH "${ref}" n)
  if(ref MATCHES "^[0-9a-fA-F]+$" AND n GREATER_EQUAL 7 AND n LESS_EQUAL 40)
    set(${out} "" PARENT_SCOPE)
    return()
  endif()
  string(REGEX REPLACE "[0-9].*$" "" prefix "${ref}")
  set(${out} "${prefix}" PARENT_SCOPE)
endfunction()

# The value after `keyword` in the declared details (encoded, as the provider passes them), or
# empty.
function(_mud_detail out keyword)
  set(value "")
  list(FIND ARGN "${keyword}" i)
  if(i GREATER -1)
    math(EXPR i "${i} + 1")
    list(LENGTH ARGN n)
    if(i LESS n)
      list(GET ARGN ${i} value)
      _mud_decode(value "${value}")
    endif()
  endif()
  set(${out} "${value}" PARENT_SCOPE)
endfunction()

# Adds what a FetchContent request declared to record `index` of the log: whether its URL is a
# git repository, its URL_HASH and, when the store answered it, the package that did.
function(_mud_fetch_details index git hash package)
  _mud_json_bool(git "${git}")
  foreach(field hash package)
    _mud_json(${field} "${${field}}")
  endforeach()
  set_property(GLOBAL APPEND_STRING PROPERTY _MUD_REQUEST_${index}_HEAD
    ",\"git\":${git},\"hash\":${hash},\"package\":${package}")
endfunction()

# The words, encoded, of the PATCH_COMMAND a FetchContent request declared (CPM.cmake's PATCHES
# become one), or nothing.
function(_mud_patch_words out)
  set(${out} "" PARENT_SCOPE)
  list(FIND ARGN "PATCH_COMMAND" i)
  if(i EQUAL -1)
    return()
  endif()
  math(EXPR i "${i} + 1")
  list(LENGTH ARGN n)
  set(words "")
  while(i LESS n)
    list(GET ARGN ${i} word)
    if(word MATCHES "^[A-Z][A-Z0-9_]*$" AND NOT word STREQUAL "COMMAND")
      break() # the next keyword of the declaration
    endif()
    if(NOT word STREQUAL "%")
      list(APPEND words "${word}")
    endif()
    math(EXPR i "${i} + 1")
  endwhile()
  set(${out} "${words}" PARENT_SCOPE)
endfunction()

# Adds to record `index` of the log that command, its words joined by spaces, when there is one:
# mud then builds the library with the project, where the command is run.
function(_mud_fetch_patch index)
  _mud_patch_words(words ${ARGN})
  if(words STREQUAL "")
    return()
  endif()
  _mud_decode_list(words ${words})
  list(JOIN words " " patch)
  _mud_json(patch "${patch}")
  set_property(GLOBAL APPEND_STRING PROPERTY _MUD_REQUEST_${index}_HEAD ",\"patch\":${patch}")
endfunction()

# A copy of `source`, the source mud pinned for the FetchContent request `name`, on which its
# PATCH_COMMAND (`words`, encoded) has run, for `out`. FetchContent itself makes it, with the
# declared command, so that the command is read and run as without mud. It is made anew when the
# source, the command or a file the command names has changed. `git`: declared with
# GIT_REPOSITORY. mud keeps no history of a source, and the command may need a repository
# (`git reset --hard`, `git am`): the copy is one, with the source as its only commit. The rest of
# ARGN is the declaration.
function(_mud_patched_source out name source git words)
  string(TOLOWER "${name}" lower)
  set(folder "${CMAKE_BINARY_DIR}/_deps/${lower}-patched")
  set(made "${source}\n${words}\n")
  _mud_decode_list(files ${words})
  foreach(file IN LISTS files)
    if(IS_ABSOLUTE "${file}" AND EXISTS "${file}" AND NOT IS_DIRECTORY "${file}")
      file(SHA256 "${file}" hash)
      string(APPEND made "${hash}\n")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
    endif()
  endforeach()
  set(${out} "${folder}/src" PARENT_SCOPE)
  set(before "")
  if(EXISTS "${folder}/made.txt")
    file(READ "${folder}/made.txt" before)
  endif()
  if(before STREQUAL made)
    return()
  endif()
  file(REMOVE_RECURSE "${folder}")
  # mud's own copy of the source is read-only, and so are the files of this one.
  if(CMAKE_HOST_WIN32)
    set(prepare attrib -R * /S /D COMMAND)
  else()
    set(prepare chmod -R u+w . COMMAND)
  endif()
  if(git)
    list(APPEND prepare git init -q --template= COMMAND git config core.autocrlf false
      COMMAND git add -A -f COMMAND git -c user.name=mud -c user.email=mud@localhost
      -c commit.gpgsign=false commit -q --no-verify --allow-empty -m source COMMAND)
  endif()
  _mud_encode(from "${source}")
  _mud_encode(to "${folder}")
  _mud_call_code(code FetchContent_Populate "${lower}-patched" QUIET SUBBUILD_DIR "${to}/subbuild"
    SOURCE_DIR "${to}/src" BINARY_DIR "${to}/build" URL "${from}"
    PATCH_COMMAND ${prepare} ${words})
  # As the declaration says (CMP0168): in this configure, or in a build of its own, whose shell
  # knows `||`.
  list(FIND ARGN "__DIRECT_POPULATION" i)
  set(direct NO)
  if(i GREATER -1)
    math(EXPR i "${i} + 1")
    list(GET ARGN ${i} direct)
  endif()
  # The project may be in a repository, whose `git apply` would pass over the copy's files.
  set(ceiling "$ENV{GIT_CEILING_DIRECTORIES}")
  set(ENV{GIT_CEILING_DIRECTORIES} "${folder}")
  # On Windows an isolated build has only Visual Studio's folders on its PATH. The command runs git,
  # and what the project names, where find_program looks for them.
  set(path "$ENV{PATH}")
  if(CMAKE_HOST_WIN32 AND NOT "$ENV{MUD_PROGRAM_PATH}" STREQUAL "")
    set(ENV{PATH} "${path};$ENV{MUD_PROGRAM_PATH}")
  endif()
  cmake_policy(PUSH)
  if(POLICY CMP0168)
    if(direct)
      cmake_policy(SET CMP0168 NEW)
    else()
      cmake_policy(SET CMP0168 OLD)
    endif()
  endif()
  cmake_language(EVAL CODE "${code}")
  cmake_policy(POP)
  set(ENV{GIT_CEILING_DIRECTORIES} "${ceiling}")
  set(ENV{PATH} "${path}")
  file(WRITE "${folder}/made.txt" "${made}")
endfunction()

# Deferred to the end of the top-level directory by the first declaration that stood in as
# populated: the configure has logged every declaration it reached, and stops here.
# Adds to record `index` of the log the GIT_SUBMODULES a FetchContent request declared: a list,
# empty for `GIT_SUBMODULES ""` (none). Nothing when it gives none, which is every submodule.
function(_mud_fetch_submodules index)
  list(FIND ARGN "GIT_SUBMODULES" i)
  if(i EQUAL -1)
    return()
  endif()
  math(EXPR i "${i} + 1")
  list(LENGTH ARGN n)
  set(paths "")
  while(i LESS n)
    list(GET ARGN ${i} path)
    _mud_decode(path "${path}")
    if(path MATCHES "^[A-Z][A-Z0-9_]*$")
      break() # the next keyword of the declaration
    endif()
    if(NOT path STREQUAL "")
      _mud_json(path "${path}")
      list(APPEND paths "${path}")
    endif()
    math(EXPR i "${i} + 1")
  endwhile()
  list(JOIN paths "," paths)
  set_property(GLOBAL APPEND_STRING PROPERTY _MUD_REQUEST_${index}_HEAD ",\"submodules\":[${paths}]")
endfunction()

function(_mud_declared_stop)
  _mud_state()
  get_property(pending GLOBAL PROPERTY _MUD_DECLARED_PENDING)
  list(JOIN pending ", " pending)
  message(FATAL_ERROR "mud: FetchContent declarations that are not built yet: ${pending}")
endfunction()

# Defines `name` as another name of the imported target `target`, for a project that took the
# package through FetchContent, where it had the library's own targets: one it may set
# properties on, as it may on those, so not an ALIAS. A library is an interface library that
# links `target`; an executable is an imported executable of the same files.
# With a third argument FOLLOW, the name is as visible as the target it names: an alias of a
# find_package answer is seen in its directory only.
function(_mud_short_name name target)
  set(scope GLOBAL)
  if(ARGV2 STREQUAL "FOLLOW")
    get_target_property(real "${target}" ALIASED_TARGET)
    if(NOT real)
      set(real "${target}")
    endif()
    get_target_property(imported "${real}" IMPORTED)
    get_target_property(global "${real}" IMPORTED_GLOBAL)
    if(imported AND NOT global)
      set(scope "")
    endif()
  endif()
  get_target_property(type "${target}" TYPE)
  if(type STREQUAL "EXECUTABLE")
    add_executable("${name}" IMPORTED ${scope})
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    set(properties IMPORTED_LOCATION)
    foreach(config IN LISTS configs)
      string(TOUPPER "${config}" config)
      list(APPEND properties IMPORTED_LOCATION_${config})
    endforeach()
    if(configs)
      set_property(TARGET "${name}" PROPERTY IMPORTED_CONFIGURATIONS "${configs}")
    endif()
    foreach(property IN LISTS properties)
      get_target_property(value "${target}" ${property})
      if(value)
        set_property(TARGET "${name}" PROPERTY ${property} "${value}")
      endif()
    endforeach()
  else()
    add_library("${name}" INTERFACE IMPORTED ${scope})
    set_property(TARGET "${name}" PROPERTY INTERFACE_LINK_LIBRARIES "${target}")
  endif()
endfunction()

# Defines store entry `pkg`'s `aliases` whose targets exist and whose names do not.
# With LINKED, for a find_package answer, an alias without `::` is not made at all. Such a name
# (`zlib`, `sodium`) may be one the project gives a target of its own, before the lookup or after
# it (azerothcore makes its own `zlib` after find_package(ZLIB)), and a target made for it could
# not be taken back. The links that name it instead reach the target it names, at the end of the
# configure, where no target has taken the name (_mud_linked_aliases). A name with `::` is what
# the package's own config file would make, and is made as before.
function(_mud_define_aliases pkg)
  foreach(i IN LISTS MUD_PKG_${pkg}_ALIASES)
    set(alias "${MUD_PKG_${pkg}_ALIAS_${i}_NAME}")
    set(target "${MUD_PKG_${pkg}_ALIAS_${i}_TARGET}")
    if(ARGV1 STREQUAL "LINKED" AND NOT alias MATCHES "::")
      if(TARGET "${target}")
        get_target_property(real "${target}" ALIASED_TARGET)
        if(NOT real)
          set(real "${target}")
        endif()
        get_target_property(global "${real}" IMPORTED_GLOBAL)
        get_property(names GLOBAL PROPERTY _MUD_LINKED_ALIASES)
        if(NOT names)
          _mud_at_end(_mud_linked_aliases)
        endif()
        if(NOT alias IN_LIST names)
          set_property(GLOBAL APPEND PROPERTY _MUD_LINKED_ALIASES "${alias}")
          set_property(GLOBAL PROPERTY _MUD_LINKED_ALIAS_${alias}_TARGET "${target}")
        endif()
        # Where a link may reach it: everywhere, or the directories at and below the lookup.
        if(global)
          set_property(GLOBAL APPEND PROPERTY _MUD_LINKED_ALIAS_${alias}_DIRS "/")
        else()
          get_property(here DIRECTORY PROPERTY SOURCE_DIR)
          set_property(GLOBAL APPEND PROPERTY _MUD_LINKED_ALIAS_${alias}_DIRS "${here}")
        endif()
      endif()
      continue()
    endif()
    if(NOT TARGET "${alias}" AND TARGET "${target}")
      _mud_short_name("${alias}" "${target}" FOLLOW)
    endif()
  endforeach()
endfunction()

# Whether a target named `name` is visible in directory `dir`: one that is not imported, or is
# imported GLOBAL, or an imported target of `dir` or of a directory above it.
function(_mud_target_in out name dir)
  if(TARGET "${name}")
    set(${out} TRUE PARENT_SCOPE)
    return()
  endif()
  while(NOT dir STREQUAL "")
    get_property(imported DIRECTORY "${dir}" PROPERTY IMPORTED_TARGETS)
    if(name IN_LIST imported)
      set(${out} TRUE PARENT_SCOPE)
      return()
    endif()
    get_property(dir DIRECTORY "${dir}" PROPERTY PARENT_DIRECTORY)
  endwhile()
  set(${out} FALSE PARENT_SCOPE)
endfunction()

# Deferred to the end of the top-level directory: a link, of any target the configure made, to a
# plain name that is an alias of a find_package answer and that no target took is pointed at the
# target the alias names, where that target is visible (wrapped.md, "FetchContent declarations";
# interception.md, "From the store"). Nothing is defined, so no name is taken from the project.
function(_mud_linked_aliases)
  get_property(names GLOBAL PROPERTY _MUD_LINKED_ALIASES)
  _mud_directories(directories)
  foreach(dir IN LISTS directories)
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    foreach(target IN LISTS targets)
      foreach(property LINK_LIBRARIES INTERFACE_LINK_LIBRARIES)
        get_target_property(items "${target}" ${property})
        if(NOT items)
          continue()
        endif()
        set(changed FALSE)
        set(result "")
        foreach(item IN LISTS items)
          set(name "${item}")
          set(only FALSE)
          if(item MATCHES "^[$]<LINK_ONLY:([^<>]+)>$")
            set(name "${CMAKE_MATCH_1}")
            set(only TRUE)
          endif()
          if(name IN_LIST names)
            _mud_target_in(taken "${name}" "${dir}")
            get_property(real GLOBAL PROPERTY _MUD_LINKED_ALIAS_${name}_TARGET)
            get_property(reach GLOBAL PROPERTY _MUD_LINKED_ALIAS_${name}_DIRS)
            set(visible FALSE)
            foreach(top IN LISTS reach)
              if(top STREQUAL "/")
                set(visible TRUE)
              else()
                cmake_path(IS_PREFIX top "${dir}" NORMALIZE under)
                if(under)
                  set(visible TRUE)
                endif()
              endif()
            endforeach()
            if(NOT taken AND visible)
              if(only)
                set(item "$<LINK_ONLY:${real}>")
              else()
                set(item "${real}")
              endif()
              set(changed TRUE)
            endif()
          endif()
          list(APPEND result "${item}")
        endforeach()
        if(changed)
          set_property(TARGET "${target}" PROPERTY ${property} "${result}")
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()

# Sets, in the scope of the function that calls it, what CMake's Find modules give in variables
# and the lookup of `name`, answered from store entry `pkg`, left unset: <Name>_FOUND,
# _INCLUDE_DIR, _INCLUDE_DIRS, _LIBRARY, _LIBRARIES and _VERSION_STRING, and the same in upper
# case where CMake's own Find<Name>.cmake uses it (FREETYPE_LIBRARIES for Freetype). The
# libraries are the entry's linked targets, so that linking them carries their usage
# requirements; the include folders are those of the targets and of what they link.
macro(_mud_result_variables name pkg)
  set(_mud_rv_targets "")
  foreach(_mud_rv_t IN LISTS MUD_PKG_${pkg}_LINK)
    if(TARGET "${_mud_rv_t}")
      list(APPEND _mud_rv_targets "${_mud_rv_t}")
    endif()
  endforeach()
  set(_mud_rv_queue "${_mud_rv_targets}")
  set(_mud_rv_seen "")
  set(_mud_rv_dirs "")
  while(_mud_rv_queue)
    list(POP_FRONT _mud_rv_queue _mud_rv_t)
    if(_mud_rv_t IN_LIST _mud_rv_seen OR NOT TARGET "${_mud_rv_t}")
      continue()
    endif()
    list(APPEND _mud_rv_seen "${_mud_rv_t}")
    get_target_property(_mud_rv_real "${_mud_rv_t}" ALIASED_TARGET)
    if(_mud_rv_real)
      list(APPEND _mud_rv_queue "${_mud_rv_real}")
      continue()
    endif()
    get_target_property(_mud_rv_values "${_mud_rv_t}" INTERFACE_INCLUDE_DIRECTORIES)
    foreach(_mud_rv_d IN LISTS _mud_rv_values)
      if(_mud_rv_d AND NOT _mud_rv_d MATCHES "[$]<" AND NOT _mud_rv_d IN_LIST _mud_rv_dirs)
        list(APPEND _mud_rv_dirs "${_mud_rv_d}")
      endif()
    endforeach()
    get_target_property(_mud_rv_values "${_mud_rv_t}" INTERFACE_LINK_LIBRARIES)
    foreach(_mud_rv_item IN LISTS _mud_rv_values)
      while(_mud_rv_item MATCHES "^[$]<LINK_ONLY:(.*)>$")
        set(_mud_rv_item "${CMAKE_MATCH_1}")
      endwhile()
      if(NOT _mud_rv_item MATCHES "[$]<" AND TARGET "${_mud_rv_item}")
        list(APPEND _mud_rv_queue "${_mud_rv_item}")
      endif()
    endforeach()
  endwhile()
  set(_mud_rv_names "${name}")
  string(TOUPPER "${name}" _mud_rv_upper)
  if(NOT _mud_rv_upper STREQUAL "${name}")
    _mud_find_module_in(_mud_rv_shipped "${name}" "${CMAKE_ROOT}/Modules")
    if(_mud_rv_shipped)
      file(READ "${CMAKE_ROOT}/Modules/Find${name}.cmake" _mud_rv_text)
      string(FIND "${_mud_rv_text}" "${_mud_rv_upper}_INCLUDE_DIR" _mud_rv_at)
      if(_mud_rv_at EQUAL -1)
        string(FIND "${_mud_rv_text}" "${_mud_rv_upper}_LIBRARIES" _mud_rv_at)
      endif()
      if(_mud_rv_at GREATER -1)
        list(APPEND _mud_rv_names "${_mud_rv_upper}")
      endif()
    endif()
  endif()
  set(_mud_rv_dir "")
  if(_mud_rv_dirs)
    list(GET _mud_rv_dirs 0 _mud_rv_dir)
  endif()
  foreach(_mud_rv_n IN LISTS _mud_rv_names)
    if(NOT DEFINED ${_mud_rv_n}_FOUND)
      set(${_mud_rv_n}_FOUND TRUE PARENT_SCOPE)
    endif()
    if(_mud_rv_dirs AND NOT DEFINED ${_mud_rv_n}_INCLUDE_DIRS)
      set(${_mud_rv_n}_INCLUDE_DIRS "${_mud_rv_dirs}" PARENT_SCOPE)
    endif()
    if(_mud_rv_dirs AND NOT DEFINED ${_mud_rv_n}_INCLUDE_DIR)
      set(${_mud_rv_n}_INCLUDE_DIR "${_mud_rv_dir}" PARENT_SCOPE)
    endif()
    if(_mud_rv_targets AND NOT DEFINED ${_mud_rv_n}_LIBRARIES)
      set(${_mud_rv_n}_LIBRARIES "${_mud_rv_targets}" PARENT_SCOPE)
    endif()
    if(_mud_rv_targets AND NOT DEFINED ${_mud_rv_n}_LIBRARY)
      set(${_mud_rv_n}_LIBRARY "${_mud_rv_targets}" PARENT_SCOPE)
    endif()
    if(NOT "${${name}_VERSION}" STREQUAL "")
      if(NOT DEFINED ${_mud_rv_n}_VERSION_STRING)
        set(${_mud_rv_n}_VERSION_STRING "${${name}_VERSION}" PARENT_SCOPE)
      endif()
      if(NOT DEFINED ${_mud_rv_n}_VERSION)
        set(${_mud_rv_n}_VERSION "${${name}_VERSION}" PARENT_SCOPE)
      endif()
    endif()
  endforeach()
endmacro()

# The short names of the store targets loaded so far, `x` of `ns::x` and the entries' `aliases`,
# and in the same order the targets they stand for.
function(_mud_store_short_names shorts_out reals_out)
  set(shorts "")
  set(reals "")
  list(LENGTH MUD_PACKAGES count)
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(p RANGE ${last})
      get_property(package_targets GLOBAL PROPERTY _MUD_PKG_${p}_TARGETS)
      foreach(target IN LISTS package_targets)
        if(target MATCHES "::([^:]+)$")
          list(APPEND shorts "${CMAKE_MATCH_1}")
          list(APPEND reals "${target}")
        endif()
      endforeach()
      foreach(i IN LISTS MUD_PKG_${p}_ALIASES)
        list(APPEND shorts "${MUD_PKG_${p}_ALIAS_${i}_NAME}")
        list(APPEND reals "${MUD_PKG_${p}_ALIAS_${i}_TARGET}")
      endforeach()
    endforeach()
  endif()
  set(${shorts_out} "${shorts}" PARENT_SCOPE)
  set(${reals_out} "${reals}" PARENT_SCOPE)
endfunction()

# Defines the short names that the link interfaces of the imported targets in ARGN use and that
# are not targets. A library that took a store package through FetchContent and linked a short
# name installs a package that links it under that name, since no ALIAS stands behind it; it is
# defined again for a project that loads the package. So is an alias with `::`, as part of what the
# package links: libtiff's links libjpeg-turbo::jpeg, where the store has ...::jpeg-static. In an
# open configure those alone: a plain name may be one of the project's.
function(_mud_define_linked_short_names)
  get_property(open GLOBAL PROPERTY _MUD_STATE_MUD_OPEN)
  _mud_store_short_names(shorts reals)
  if(NOT shorts)
    return()
  endif()
  foreach(target IN LISTS ARGN)
    get_target_property(links "${target}" INTERFACE_LINK_LIBRARIES)
    if(NOT links)
      continue()
    endif()
    foreach(item IN LISTS links)
      while(item MATCHES "^\\$<LINK_ONLY:(.*)>$")
        set(item "${CMAKE_MATCH_1}")
      endwhile()
      if(NOT item MATCHES "^[A-Za-z0-9_.+:-]+$" OR TARGET "${item}" OR
          (open AND NOT item MATCHES "::"))
        continue()
      endif()
      set(follow "")
      if(item MATCHES "::")
        set(follow FOLLOW)
      endif()
      # Never the target that links the name: a library's own Find module answered from the
      # store makes `ns::x` link the plain `x` it found (curl's CURL::zstd links `zstd`), and
      # `x` standing for `ns::x` would be a cycle.
      list(LENGTH shorts n)
      math(EXPR last "${n} - 1")
      foreach(i RANGE ${last})
        list(GET shorts ${i} short)
        list(GET reals ${i} real)
        if(short STREQUAL item AND NOT real STREQUAL target AND TARGET "${real}")
          _mud_short_name("${item}" "${real}" ${follow})
          break()
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()

# The file of the library called `name` (`z` of `-lz`) in the lib folders of the store entries whose
# prefixes ARGN has, or empty.
function(_mud_store_library out name)
  set(${out} "" PARENT_SCOPE)
  # The shared one where there is one: the store has it only when it was asked for.
  set(files "lib${name}${CMAKE_SHARED_LIBRARY_SUFFIX}" "lib${name}.a")
  if(CMAKE_HOST_WIN32)
    string(REGEX REPLACE "[.][Ll][Ii][Bb]$" "" name "${name}")
    set(files "${name}.lib" "${name}_static.lib" "${name}d.lib" "${name}_staticd.lib" ${files})
  endif()
  foreach(prefix IN LISTS ARGN)
    foreach(file IN LISTS files)
      foreach(folder IN ITEMS lib lib64)
        if(EXISTS "${prefix}/${folder}/${file}")
          set(${out} "${prefix}/${folder}/${file}" PARENT_SCOPE)
          return()
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()

# `items`, the link items a store package gives a project, in `out`, with each library that they
# name without a folder (`z`, `-lz`) and that one of the entries in ARGN holds named by its file:
# the package was built against that one, and the linker would look for the name in the machine's
# folders. In an open configure a short name of a store target (_mud_store_short_names) becomes
# the target: defined, as elsewhere, it would take the project's own link of the name too.
# `target` is the one that links the items, which none of them may become.
function(_mud_name_files out items target)
  set(shorts "")
  if(MUD_OPEN)
    _mud_store_short_names(shorts reals)
  endif()
  set(result "")
  foreach(item IN LISTS items)
    set(names "${item}")
    set(head "")
    set(tail "")
    if(item MATCHES "^(([$]<([$]<.*>|[01]|LINK_ONLY|BUILD_INTERFACE|INSTALL_INTERFACE):)*)([^<>]*)(>*)$")
      set(head "${CMAKE_MATCH_1}")
      set(names "${CMAKE_MATCH_4}")
      set(tail "${CMAKE_MATCH_5}")
    endif()
    set(new "")
    if(names MATCHES "^(debug|optimized|general)$") # keywords of target_link_libraries
      set(new "")
    elseif(names MATCHES "^[A-Za-z0-9_+][A-Za-z0-9_.+-]*$")
      set(imported FALSE)
      if(TARGET "${names}")
        get_target_property(imported "${names}" IMPORTED)
      endif()
      if(NOT imported)
        list(FIND shorts "${names}" i)
        if(i GREATER -1)
          list(GET reals ${i} real)
          if(TARGET "${real}" AND NOT real STREQUAL target)
            set(new "${real}")
          endif()
        endif()
        if(new STREQUAL "")
          _mud_store_library(new "${names}" ${ARGN})
        endif()
      endif()
    elseif(names MATCHES "(^|[ ,:])-l")
      # Several flags in one item: CMake passes one that starts with `-` on as it is written, so
      # those at the front become items of their own.
      while(names MATCHES "^ *(-l([^ ]+))(.*)$")
        set(flag "${CMAKE_MATCH_1}")
        set(name "${CMAKE_MATCH_2}")
        set(names "${CMAKE_MATCH_3}")
        _mud_store_library(file "${name}" ${ARGN})
        if(file STREQUAL "")
          set(file "${flag}")
        endif()
        list(APPEND new "${file}")
      endwhile()
      set(rest "")
      while(names MATCHES "^(.*[ ,:])-l([^ ,]+)(.*)$")
        set(names "${CMAKE_MATCH_1}")
        set(name "${CMAKE_MATCH_2}")
        set(after "${CMAKE_MATCH_3}")
        _mud_store_library(file "${name}" ${ARGN})
        if(file STREQUAL "")
          set(file "-l${name}")
        elseif(file MATCHES " ")
          set(file "\"${file}\"")
        endif()
        string(PREPEND rest "${file}${after}")
      endwhile()
      string(STRIP "${names}${rest}" rest)
      if(NOT rest STREQUAL "")
        list(APPEND new "${rest}")
      endif()
    endif()
    if(new STREQUAL "")
      list(APPEND result "${item}")
    else()
      list(APPEND result "${head}${new}${tail}")
    endif()
  endforeach()
  set(${out} "${result}" PARENT_SCOPE)
endfunction()

# The same for the link interfaces of the imported targets in ARGN, which a lookup answered from
# store entry `pkg` created.
function(_mud_name_target_files pkg)
  foreach(target IN LISTS ARGN)
    set(properties INTERFACE_LINK_LIBRARIES IMPORTED_LINK_INTERFACE_LIBRARIES)
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    if(configs)
      foreach(config IN LISTS configs)
        string(TOUPPER "${config}" config)
        list(APPEND properties IMPORTED_LINK_INTERFACE_LIBRARIES_${config})
      endforeach()
    endif()
    foreach(property IN LISTS properties)
      get_target_property(items "${target}" ${property})
      if(items)
        _mud_name_files(files "${items}" "${target}" ${MUD_PKG_${pkg}_ROOTS})
        if(NOT files STREQUAL items)
          set_property(TARGET "${target}" PROPERTY ${property} "${files}")
        endif()
      endif()
    endforeach()
  endforeach()
endfunction()

# FetchContent_MakeAvailable(<name>), with the details of its FetchContent_Declare as ARGN.
function(_mud_fetchcontent name)
  _mud_state()
  _mud_check_name("${name}" "FetchContent name")
  set(ref "")
  set(hash "")
  set(git TRUE)
  _mud_detail(url GIT_REPOSITORY ${ARGN})
  if(url STREQUAL "")
    set(git FALSE)
    _mud_detail(url URL ${ARGN})
    _mud_detail(hash URL_HASH ${ARGN})
    if(hash STREQUAL "")
      _mud_detail(md5 URL_MD5 ${ARGN})
      if(NOT md5 STREQUAL "")
        set(hash "MD5=${md5}")
      endif()
    endif()
  else()
    _mud_detail(ref GIT_TAG ${ARGN})
    # `origin/main` is the branch `main` of the clone's remote, as CMake's documentation has it.
    string(REGEX REPLACE "^origin/" "" ref "${ref}")
  endif()
  _mud_without_credentials(url "${url}")
  # By URL. By name only when no URL was declared, or when packages share the URL and GIT_TAG
  # has no prefix to tell them apart by: a URL that matches nothing means a different project,
  # whatever its name.
  string(TOLOWER "${name}" lower)
  list(FIND MUD_NAMES_LOWER "${lower}" k)
  if(k GREATER -1)
    list(GET MUD_NAME_PKG ${k} named)
  else()
    list(FIND MUD_PACKAGES "${lower}" named)
  endif()
  set(pkg -1)
  set(shared FALSE)
  if(NOT url STREQUAL "")
    _mud_normalize_url(key "${url}")
    _mud_ref_prefix(prefix "${ref}")
    set(i 0)
    foreach(candidate IN LISTS MUD_URL_KEYS)
      if(candidate STREQUAL key)
        list(GET MUD_URL_PKGS ${i} p)
        if("${MUD_URL_${i}_REF}" STREQUAL "")
          set(pkg ${p})
        else()
          set(shared TRUE)
          if(prefix STREQUAL "" AND p EQUAL named)
            set(pkg ${p})
          elseif(NOT prefix STREQUAL "" AND "${prefix}" STREQUAL "${MUD_URL_${i}_REF}")
            set(pkg ${p})
          endif()
        endif()
      endif()
      math(EXPR i "${i} + 1")
    endforeach()
  else()
    set(pkg ${named})
  endif()

  # An entry built for one declaration of the project's does not answer another one: another
  # repository, GIT_TAG or archive is a new declaration.
  set(redeclared FALSE)
  if(MUD_PROJECT AND pkg GREATER -1 AND MUD_PKG_${pkg}_DECLARED)
    string(TOLOWER "${hash}" lower_hash)
    if(NOT "${url}" STREQUAL "${MUD_PKG_${pkg}_DECLARED_URL}")
      set(redeclared TRUE)
    elseif("${MUD_PKG_${pkg}_DECLARED_HASH}" STREQUAL "")
      if(NOT "${ref}" STREQUAL "${MUD_PKG_${pkg}_DECLARED_REF}")
        set(redeclared TRUE)
      endif()
    elseif(NOT lower_hash STREQUAL "" AND
           NOT lower_hash STREQUAL "${MUD_PKG_${pkg}_DECLARED_HASH}")
      set(redeclared TRUE)
    endif()
  endif()
  # Nor does the store's copy, which nobody patched, answer a declaration with a patch.
  set(patched_since FALSE)
  if(MUD_PROJECT AND pkg GREATER -1 AND NOT redeclared AND MUD_PKG_${pkg}_DECLARED
      AND NOT MUD_PKG_${pkg}_IN_TREE)
    _mud_patch_words(words ${ARGN})
    if(NOT words STREQUAL "")
      set(redeclared TRUE)
      set(patched_since TRUE)
    endif()
  endif()

  if(pkg EQUAL -1 OR redeclared)
    set(from "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt")
    # Without a URL there may be nothing to fetch: FetchContent then adds a folder that is there,
    # as add_subdirectory would. An open build leaves it any such request; an isolated one that of
    # a folder in the project's or library's own tree, unless a library's names a mud package.
    if(url STREQUAL "")
      set(left ${MUD_OPEN})
      _mud_detail(source SOURCE_DIR ${ARGN})
      if(NOT left AND IS_ABSOLUTE "${source}" AND NOT lower IN_LIST MUD_PACKAGE_NAMES_LOWER)
        _mud_own_trees(trees "SOURCE;BINARY")
        _mud_in_trees(left "${source}" ${trees} "${MUD_PROJECT_DIR}")
      endif()
      if(left)
        _mud_begin(FetchContent "${name}" library TRUE FALSE "" "" "" "" "${from}")
        _mud_finish(targets library TRUE)
        return()
      endif()
    endif()
    _mud_begin(FetchContent "${name}" not-found TRUE FALSE "" "" "${url}" "${ref}" "${from}")
    get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
    math(EXPR index "${index} - 1")
    _mud_fetch_details(${index} ${git} "${hash}" "")
    _mud_fetch_patch(${index} ${ARGN})
    # SOURCE_SUBDIR: where FetchContent looks for the library's CMakeLists.txt.
    _mud_detail(subdir SOURCE_SUBDIR ${ARGN})
    if(NOT subdir STREQUAL "")
      _mud_json(subdir "${subdir}")
      set_property(GLOBAL APPEND_STRING PROPERTY _MUD_REQUEST_${index}_HEAD ",\"subdir\":${subdir}")
    endif()
    _mud_fetch_submodules(${index} ${ARGN})
    if(shared AND pkg EQUAL -1)
      set(reason "packages share ${url}; GIT_TAG ${ref} and the name ${name} mean none of this build's")
    elseif(patched_since)
      set(reason "its declaration patches the source")
    elseif(redeclared)
      string(CONCAT reason "the store's ${MUD_PKG_${pkg}_NAME} was built for "
        "${MUD_PKG_${pkg}_DECLARED_URL} ${MUD_PKG_${pkg}_DECLARED_REF}"
        "${MUD_PKG_${pkg}_DECLARED_HASH}, and this declares ${url} ${ref}${lower_hash}")
    elseif(NOT url STREQUAL "")
      set(reason "no package of this build has the URL ${key}")
    else()
      set(reason "")
    endif()
    _mud_finish(targets not-found FALSE "${reason}")
    # The project's own declaration of a source: mud builds it between configures. Until then
    # it stands in as populated by an empty folder, so that the configure goes on and logs the
    # declarations after it; it stops at the end of the top-level directory.
    # Left to FetchContent, which fetches it as it does without mud (mud init's observing
    # configure, and an open one whose declared libraries mud's copies did not fit).
    if(MUD_OBSERVE)
      return()
    endif()
    if(MUD_PROJECT AND NOT url STREQUAL "")
      string(TOLOWER "${name}" lower)
      set(placeholder "${MUD_HOOK_DIR}/declared/${lower}")
      file(MAKE_DIRECTORY "${placeholder}")
      FetchContent_SetPopulated("${name}" SOURCE_DIR "${placeholder}" BINARY_DIR "${placeholder}")
      get_property(pending GLOBAL PROPERTY _MUD_DECLARED_PENDING)
      if("${pending}" STREQUAL "")
        _mud_at_end(_mud_declared_stop)
      endif()
      set_property(GLOBAL APPEND PROPERTY _MUD_DECLARED_PENDING "${name}")
      return()
    endif()
    message(FATAL_ERROR "mud: FetchContent request ${name} (${url}) is not a dependency of this build")
  endif()

  # A declared library built in the project's tree: FetchContent itself takes the request on,
  # with mud's pinned source as FETCHCONTENT_SOURCE_DIR_<NAME>, so that nothing is downloaded. It
  # populates the library and adds its subdirectory when it has a CMake build of its own (with
  # SOURCE_SUBDIR, EXCLUDE_FROM_ALL and SYSTEM as declared), as without mud; without one the
  # project compiles its files. The variable is set in the scope of the
  # FetchContent_MakeAvailable call (_mud_provide_dependency passes it on).
  if(MUD_PKG_${pkg}_IN_TREE)
    _mud_begin(FetchContent "${name}" store TRUE FALSE "" "" "${url}" "${ref}"
      "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt")
    get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
    math(EXPR index "${index} - 1")
    _mud_fetch_details(${index} ${git} "${hash}" "${MUD_PKG_${pkg}_NAME}")
    _mud_finish(targets store TRUE)
    # Given a source folder, FetchContent makes no build folder; it would have made one, which
    # a project that compiles the files itself may write into.
    _mud_detail(binary BINARY_DIR ${ARGN})
    if(binary STREQUAL "")
      string(TOLOWER "${name}" lower)
      set(binary "${FETCHCONTENT_BASE_DIR}/${lower}-build")
    endif()
    file(MAKE_DIRECTORY "${binary}")
    string(TOUPPER "${name}" upper)
    set(source "${MUD_PKG_${pkg}_SOURCE}")
    _mud_patch_words(words ${ARGN})
    if(NOT words STREQUAL "")
      _mud_patched_source(source "${name}" "${source}" ${git} "${words}" ${ARGN})
    endif()
    # FetchContent keeps the variable in the cache; the next configure forgets it when the hook
    # loads, and gives it again from the source mud pins then.
    set(forget "${_MUD_IN_TREE_SOURCE_VARS}")
    list(APPEND forget "FETCHCONTENT_SOURCE_DIR_${upper}")
    list(REMOVE_DUPLICATES forget)
    set(_MUD_IN_TREE_SOURCE_VARS "${forget}" CACHE INTERNAL "")
    set(_MUD_IN_TREE_FETCHCONTENT_SOURCE_DIR_${upper} "${source}" CACHE INTERNAL "")
    set(_mud_in_tree_variable "FETCHCONTENT_SOURCE_DIR_${upper}" PARENT_SCOPE)
    set(_mud_in_tree_source "${source}" PARENT_SCOPE)
    return()
  endif()

  # FetchContent targets are visible everywhere; imported targets only where they were found.
  set(CMAKE_FIND_PACKAGE_TARGETS_GLOBAL TRUE)
  _mud_begin(FetchContent "${name}" store TRUE FALSE "" "" "${url}" "${ref}"
    "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt")
  get_property(index GLOBAL PROPERTY _MUD_REQUEST_COUNT)
  math(EXPR index "${index} - 1")
  _mud_fetch_details(${index} ${git} "${hash}" "${MUD_PKG_${pkg}_NAME}")
  _mud_log_start()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  set_property(GLOBAL PROPERTY _MUD_FRAME_${depth}_PKG ${pkg})
  _mud_load_threads(GLOBAL)
  _mud_load_closure(${pkg} GLOBAL)
  # Kept to the entry and its dependencies, as a find_package answered from the store is.
  _mud_confine_enter()
  set(CMAKE_FIND_ROOT_PATH "${MUD_PKG_${pkg}_ROOTS}")
  foreach(kind INCLUDE LIBRARY PACKAGE)
    set(CMAKE_FIND_ROOT_PATH_MODE_${kind} ONLY)
  endforeach()
  _mud_store_suffixes(CMAKE_FIND_LIBRARY_SUFFIXES)
  # Config mode first where there is a config file: the library's own target names exist only
  # there (PNG::png_static, freetype). Then the default lookup, for a Find module's names.
  set(found FALSE)
  set(module_path "${CMAKE_MODULE_PATH}")
  foreach(find IN LISTS MUD_PKG_${pkg}_NAMES)
    string(TOLOWER "${find}" lower)
    # A Find module of the project's for this name may be what asks (vcpkg-tool's Findfmt.cmake): the
    # lookup below would run it again, and its request, FetchContent being in it already, would no
    # more come here but add the source.
    get_property(searching GLOBAL PROPERTY _MUD_SEARCHING)
    set(CMAKE_MODULE_PATH "${module_path}")
    if(lower IN_LIST searching)
      set(CMAKE_MODULE_PATH "")
    endif()
    set_property(GLOBAL APPEND PROPERTY _MUD_SEARCHING "${lower}")
    list(FIND MUD_NAMES_LOWER "${lower}" k)
    _mud_point_at_store("${find}" ${k} "")
    _mud_components(components "${find}")
    set(config_found FALSE)
    if(NOT MUD_NAME_${k}_MODULE_ONLY AND NOT "${MUD_NAME_${k}_DIR}" STREQUAL "")
      find_package("${find}" CONFIG QUIET ${components} GLOBAL BYPASS_PROVIDER
        NO_CMAKE_ENVIRONMENT_PATH NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY NO_CMAKE_SYSTEM_PATH
        NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
      set(config_found ${${find}_FOUND})
    endif()
    _mud_has_find_module(has_module "${find}")
    if(MUD_NAME_${k}_MODULE_ONLY)
      find_package("${find}" MODULE QUIET GLOBAL BYPASS_PROVIDER)
    elseif(has_module)
      find_package("${find}" QUIET GLOBAL BYPASS_PROVIDER)
    elseif(NOT config_found)
      find_package("${find}" QUIET ${components} GLOBAL BYPASS_PROVIDER NO_CMAKE_ENVIRONMENT_PATH
        NO_SYSTEM_ENVIRONMENT_PATH NO_CMAKE_PACKAGE_REGISTRY NO_CMAKE_SYSTEM_PATH
        NO_CMAKE_SYSTEM_PACKAGE_REGISTRY)
    endif()
    _mud_searched()
    string(TOUPPER "${find}" upper)
    if(${find}_FOUND OR ${upper}_FOUND)
      set(found TRUE)
    endif()
  endforeach()
  _mud_confine_leave()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  math(EXPR depth "${depth} - 1")
  _mud_frame_targets(own created ${depth})
  _mud_outside(outside "${MUD_PKG_${pkg}_ROOTS}" "" FALSE ${own})
  set(reason "")
  if(NOT outside STREQUAL "")
    set(reason "the store's copy of ${MUD_PKG_${pkg}_NAME} does not provide it: ${outside}")
  elseif(NOT found)
    list(JOIN MUD_PKG_${pkg}_NAMES ", " names)
    string(CONCAT reason "the store's copy of ${MUD_PKG_${pkg}_NAME} does not provide it: "
      "no lookup of ${names} found it")
  endif()
  if(NOT reason STREQUAL "")
    _mud_finish(targets store-rejected FALSE "${reason}")
    message(FATAL_ERROR "mud: FetchContent request ${name}: ${reason}")
  endif()
  _mud_finish(targets store TRUE)
  set_property(DIRECTORY APPEND PROPERTY _MUD_STORE_TARGETS ${targets})
  set_property(GLOBAL APPEND PROPERTY _MUD_PKG_${pkg}_TARGETS ${targets})
  _mud_define_linked_short_names(${targets})

  # Targets an earlier find_package in this directory loaded without GLOBAL.
  get_property(store_targets DIRECTORY PROPERTY _MUD_STORE_TARGETS)
  foreach(target IN LISTS store_targets)
    if(TARGET "${target}")
      get_target_property(global "${target}" IMPORTED_GLOBAL)
      if(NOT global)
        set_property(TARGET "${target}" PROPERTY IMPORTED_GLOBAL TRUE)
      endif()
    endif()
  endforeach()

  # A subdirectory build defines both `x` and `ns::x`, an installed package only `ns::x`. Every
  # target of the package that is visible here, also those an earlier lookup loaded.
  get_property(package_targets GLOBAL PROPERTY _MUD_PKG_${pkg}_TARGETS)
  list(REMOVE_DUPLICATES package_targets)
  foreach(target IN LISTS package_targets)
    # Two steps: in one condition "${CMAKE_MATCH_1}" would be expanded before MATCHES sets it,
    # and would test the previous target's short name.
    if(NOT TARGET "${target}" OR NOT target MATCHES "::([^:]+)$")
      continue()
    endif()
    set(short "${CMAKE_MATCH_1}")
    if(NOT TARGET "${short}")
      _mud_short_name("${short}" "${target}")
    endif()
  endforeach()
  _mud_define_aliases(${pkg})

  # ${<name>_SOURCE_DIR} still leads to the library's files, ${<name>_BINARY_DIR} to what was
  # built from them: the entry's install prefix.
  FetchContent_SetPopulated("${name}" SOURCE_DIR "${MUD_PKG_${pkg}_SOURCE}"
    BINARY_DIR "${MUD_PKG_${pkg}_PREFIX}")
endfunction()

# --- include(Find<Name>) ----------------------------------------------------------------------

# The names whose search the hook has handed to CMake (find_package with BYPASS_PROVIDER), in the
# order the searches nest, in lower case: a Find module of the hook's folder that such a search
# reaches is the one CMake would have read without the folder. Ends the innermost.
function(_mud_searched)
  get_property(searching GLOBAL PROPERTY _MUD_SEARCHING)
  list(POP_BACK searching)
  set_property(GLOBAL PROPERTY _MUD_SEARCHING "${searching}")
endfunction()

# The Find module for `name` that CMake would read without the hook's folder, or empty. EXISTS
# ignores case where the file system does, as CMake's own search does.
function(_mud_real_module out name)
  _mud_module_path(dirs)
  foreach(dir IN LISTS dirs ITEMS "${CMAKE_ROOT}/Modules")
    if(EXISTS "${dir}/Find${name}.cmake")
      set(${out} "${dir}/Find${name}.cmake" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  set(${out} "" PARENT_SCOPE)
endfunction()

# What a Find<Name>.cmake of the hook's folder does, decided for the file that calls this (the
# name is the file's, as the include or search spelled it). Reached by a search the hook handed
# to CMake, it reads the module CMake would have read: `real_out` is that module, and with none
# <Name>_FOUND is set false. Reached by the search CMake goes on with after the provider left
# <Name>_FOUND not true, it does nothing but set it false: the provider has answered. Reached by include(Find<Name>), it looks <Name> up through the
# provider, as the include would have looked it up in the module: `args_out` is the find_package
# call, with what <Name>_FIND_* asks for when the includer set it. The module does the include or
# the lookup itself, so that the policies it runs under are the search's or the includer's, not
# those this function was defined with.
function(_mud_included_find real_out args_out)
  get_filename_component(name "${CMAKE_CURRENT_LIST_FILE}" NAME)
  string(REGEX REPLACE "^Find(.*)[.]cmake$" "\\1" name "${name}")
  string(TOLOWER "${name}" lower)
  get_property(searching GLOBAL PROPERTY _MUD_SEARCHING)
  get_property(continued GLOBAL PROPERTY _MUD_CONTINUED)
  set(${real_out} "" PARENT_SCOPE)
  unset(${args_out} PARENT_SCOPE)
  if(lower STREQUAL continued)
    set_property(GLOBAL PROPERTY _MUD_CONTINUED "")
    set(${name}_FOUND FALSE PARENT_SCOPE)
    return()
  endif()
  if(lower IN_LIST searching)
    _mud_real_module(real "${name}")
    if(real STREQUAL "")
      set(${name}_FOUND FALSE PARENT_SCOPE)
    endif()
    set(${real_out} "${real}" PARENT_SCOPE)
    return()
  endif()
  set(args "${name}")
  if(NOT "${${name}_FIND_VERSION}" STREQUAL "")
    list(APPEND args "${${name}_FIND_VERSION}")
    if(${name}_FIND_VERSION_EXACT)
      list(APPEND args EXACT)
    endif()
  endif()
  if(${name}_FIND_QUIETLY)
    list(APPEND args QUIET)
  endif()
  if(${name}_FIND_REQUIRED)
    list(APPEND args REQUIRED)
  endif()
  if(NOT "${${name}_FIND_COMPONENTS}" STREQUAL "")
    list(APPEND args COMPONENTS ${${name}_FIND_COMPONENTS})
  endif()
  set(${args_out} "${args}" PARENT_SCOPE)
  set(_mud_included_from "${CMAKE_PARENT_LIST_FILE}" PARENT_SCOPE)
endfunction()

# After the provider: CMake goes on with its own search for `name` when the provider leaves
# <name>_FOUND not true, which may reach the hook's Find<name>.cmake. That module is told so, and
# ends the search: the lookup was answered, and would otherwise be looked up again, and again.
function(_mud_continued name)
  if(NOT ${name}_FOUND)
    string(TOLOWER "${name}" lower)
    set_property(GLOBAL PROPERTY _MUD_CONTINUED "${lower}")
  endif()
endfunction()

# --- An open configure ------------------------------------------------------------------------

# A project with no mud.toml, or whose from-machine is "*" (MUD_OPEN), is configured as CMake
# configures it without mud: a find_package that no package of the build answers is logged, and
# CMake's own search goes on in the caller's scope, as if there were no provider. `out` is true
# for such a lookup. One nested in a store package's own files stays that package's business; one
# that a Find module of the project's makes does not, whatever the module answers.
function(_mud_open_lookup out name)
  set(${out} FALSE PARENT_SCOPE)
  get_property(open GLOBAL PROPERTY _MUD_STATE_MUD_OPEN)
  if(NOT open)
    return()
  endif()
  get_property(MUD_NAMES_LOWER GLOBAL PROPERTY _MUD_STATE_MUD_NAMES_LOWER)
  _mud_keyword_values(names NAMES ${ARGN})
  _mud_known_name(k "${name}" ${names})
  if(k GREATER -1)
    return()
  endif()
  get_property(MUD_LEFT_OUT GLOBAL PROPERTY _MUD_STATE_MUD_LEFT_OUT)
  string(TOLOWER "${name}" lower)
  if(lower IN_LIST MUD_LEFT_OUT)
    return()
  endif()
  get_property(depth GLOBAL PROPERTY _MUD_DEPTH)
  if(depth GREATER 0)
    _mud_in_free_lookup(free)
    if(NOT free)
      return()
    endif()
  endif()
  set(${out} TRUE PARENT_SCOPE)
  if(NOT name MATCHES "^[A-Za-z0-9_.+-]+$")
    return()
  endif()
  set(required FALSE)
  if("REQUIRED" IN_LIST ARGN OR CMAKE_REQUIRE_FIND_PACKAGE_${name})
    set(required TRUE)
  endif()
  set(quiet FALSE)
  if("QUIET" IN_LIST ARGN)
    set(quiet TRUE)
  endif()
  _mud_mode(mode ${ARGN})
  set(version "")
  if(ARGC GREATER 2)
    _mud_decode(first "${ARGV2}")
    if(first MATCHES "^[0-9]")
      set(version "${first}")
    endif()
  endif()
  _mud_keyword_items(components COMPONENTS ${ARGN})
  _mud_keyword_items(required_components REQUIRED ${ARGN})
  list(APPEND components ${required_components})
  _mud_begin(find_package "${name}" machine ${required} ${quiet} "${mode}" "${version}" "" ""
    "${CMAKE_CURRENT_LIST_FILE}" ${components})
  _mud_add_names(${names})
  _mud_finish(targets machine FALSE)
endfunction()

# The last lookups are found after their log is written.
get_property(_mud_open GLOBAL PROPERTY _MUD_STATE_MUD_OPEN)
if(_mud_open)
  _mud_at_end(_mud_write_found ".")
endif()

# --- The provider -----------------------------------------------------------------------------

# Variables of the provider's own scope that are never the lookup's results: the hook's, and
# those CMake sets for any function call.
set_property(GLOBAL PROPERTY _MUD_OWN_VARIABLES
  "^(_mud_|ARGC$|ARGN$|ARGV[0-9]*$|CMAKE_CURRENT_FUNCTION)")

# Lists in `names` every variable of the provider's scope, and in `records` the same with their
# values, one item each: the name, the character 2, the value. A large package's lookups set
# thousands of variables (Qt's), and every lookup is recorded twice, so the values are read by
# one string(CONFIGURE), not by a command each. It reads `@NAME@` for the characters below; a
# variable whose name has another is added on its own.
macro(_mud_record names records)
  get_cmake_property(${names} VARIABLES)
  get_property(_mud_own GLOBAL PROPERTY _MUD_OWN_VARIABLES)
  list(FILTER ${names} EXCLUDE REGEX "${_mud_own}")
  string(ASCII 1 _mud_end)
  string(ASCII 2 _mud_is)
  set(_mud_plain "${${names}}")
  set(_mud_odd "")
  if(_mud_plain MATCHES "[^A-Za-z0-9/_.+;-]")
    set(_mud_odd "${${names}}")
    list(FILTER _mud_plain EXCLUDE REGEX "[^A-Za-z0-9/_.+-]")
    list(FILTER _mud_odd INCLUDE REGEX "[^A-Za-z0-9/_.+-]")
  endif()
  list(TRANSFORM _mud_plain REPLACE "^(.+)$" "\\1${_mud_is}@\\1@${_mud_end}")
  list(JOIN _mud_plain "" _mud_plain)
  string(CONFIGURE "${_mud_plain}" ${records} @ONLY)
  foreach(_mud_v IN LISTS _mud_odd)
    string(APPEND ${records} "${_mud_v}${_mud_is}${${_mud_v}}${_mud_end}")
  endforeach()
  # The characters that would split or join the items of a list become others: the values are
  # compared, never read back.
  set(_mud_i 3)
  foreach(_mud_c IN ITEMS "\\" "[" "]" ";")
    string(ASCII ${_mud_i} _mud_s)
    string(REPLACE "${_mud_c}" "${_mud_s}" ${records} "${${records}}")
    math(EXPR _mud_i "${_mud_i} + 1")
  endforeach()
  string(REPLACE "${_mud_end}" ";" ${records} "${${records}}")
endmacro()

# Records every variable of the provider's scope and its value, before the lookup.
macro(_mud_snapshot)
  _mud_record(_mud_before _mud_was)
endmacro()

# Gives the caller what the lookup left in the provider's scope: every variable it set or
# changed, and none it unset. A variable whose value is now its cache entry's is unset in the
# caller rather than set, so that the caller reads the cache entry, as it would have.
#
# But nothing named CMAKE_* of the lookups mud makes itself before a project's own CMake runs
# (mud-deps.cmake, included from mud-targets.cmake): they set how the commands after them work,
# and the project has not asked for the package. SDL2_mixer's config file leaves
# CMAKE_FIND_PACKAGE_PREFER_CONFIG on, and no Find module of the project would run any more. The
# folders of modules it added are given to the packages that need them (_mud_entry_module_path).
macro(_mud_propagate)
  _mud_record(_mud_after _mud_now)
  list(REMOVE_ITEM _mud_now "" ${_mud_was})
  list(TRANSFORM _mud_now REPLACE "${_mud_is}.*$" "")
  get_filename_component(_mud_file "${CMAKE_CURRENT_LIST_FILE}" NAME)
  get_filename_component(_mud_parent "${CMAKE_PARENT_LIST_FILE}" NAME)
  get_property(_mud_depth GLOBAL PROPERTY _MUD_DEPTH) # above 0: a package's own lookup
  if(NOT _mud_depth GREATER 0 AND
     ("${_mud_file} ${_mud_parent}" STREQUAL "mud-deps.cmake mud-targets.cmake" OR
      _mud_parent STREQUAL "mud-deps.cmake")) # through a file of vcpkg's
    list(FILTER _mud_now EXCLUDE REGEX "^CMAKE_")
    list(FILTER _mud_before EXCLUDE REGEX "^CMAKE_")
    set_property(GLOBAL APPEND PROPERTY _MUD_LEFT_VARIABLES ${_mud_now}) # _mud_forget_left
    foreach(_mud_v IN LISTS _mud_now)
      set_property(GLOBAL PROPERTY "_MUD_LEFT_VALUE_${_mud_v}" "${${_mud_v}}")
    endforeach()
  endif()
  foreach(_mud_v IN LISTS _mud_now)
    if(DEFINED "CACHE{${_mud_v}}" AND "${${_mud_v}}" STREQUAL "$CACHE{${_mud_v}}")
      if("${_mud_v}" IN_LIST _mud_before)
        unset("${_mud_v}" PARENT_SCOPE)
      endif()
    else()
      set("${_mud_v}" "${${_mud_v}}" PARENT_SCOPE)
    endif()
  endforeach()
  list(REMOVE_ITEM _mud_before ${_mud_after})
  foreach(_mud_v IN LISTS _mud_before)
    unset("${_mud_v}" PARENT_SCOPE)
  endforeach()
endmacro()

# A function, so that the arguments reach the hook exactly as written: a macro's arguments are
# substituted as text and read again, and a backslash in them (C:\Users) starts an escape
# sequence unless the calling project sets CMP0219 (CMake 4.4), which the hook cannot do for it.
# find_package results are variables in the caller's scope, so what the lookup changed in the
# function's scope is copied back to the caller (_mud_propagate). Functions, macros and targets
# a Find module or config file defines are not scoped and need nothing.
function(_mud_provide_dependency _mud_method _mud_name)
  # Set by target discovery's second configure (probe.cpp), once everything is loaded: a lookup of
  # one of these names is only noted, to tell what a package looks up itself.
  get_property(_mud_noted GLOBAL PROPERTY _MUD_NOTED_NAMES)
  if(_mud_noted AND _mud_method STREQUAL "FIND_PACKAGE")
    string(TOLOWER "${_mud_name}" _mud_lower)
    if(_mud_lower IN_LIST _mud_noted)
      get_property(_mud_file GLOBAL PROPERTY _MUD_NOTED_FILE)
      file(APPEND "${_mud_file}" "\t${_mud_lower}\n")
      set("${_mud_name}_FOUND" TRUE PARENT_SCOPE)
      return()
    endif()
  endif()
  set(_mud_given "")
  if(ARGC GREATER 2)
    math(EXPR _mud_last "${ARGC} - 1")
    foreach(_mud_i RANGE 2 ${_mud_last})
      _mud_encode(_mud_arg "${ARGV${_mud_i}}")
      list(APPEND _mud_given "${_mud_arg}")
    endforeach()
  endif()
  set_property(GLOBAL PROPERTY _MUD_CONTINUED "")
  if(NOT _mud_method STREQUAL "FIND_PACKAGE")
    set(_mud_in_tree_variable "")
    _mud_fetchcontent("${_mud_name}" ${_mud_given})
    if(NOT _mud_in_tree_variable STREQUAL "")
      set(${_mud_in_tree_variable} "${_mud_in_tree_source}" PARENT_SCOPE)
    endif()
    return()
  endif()
  _mud_open_lookup(_mud_left "${_mud_name}" ${_mud_given})
  if(_mud_left)
    # CMake takes a <Name>_FOUND that is TRUE, ON, YES, Y or 1 for the provider's answer and does
    # not search: one an earlier lookup left (find_package(Qt6 COMPONENTS Core), then another of
    # Gui) becomes 2, a number that is true for if(), also with the value written out
    # (`if(${Qt6_FOUND})`): a module may return early on it, or read it from the cache (FreeRDP's
    # FindOSS.cmake).
    if("${${_mud_name}_FOUND}")
      set("${_mud_name}_FOUND" 2 PARENT_SCOPE)
    endif()
    return()
  endif()
  _mud_snapshot()
  _mud_find_begin("${_mud_name}" ${_mud_given})
  if(NOT _mud_search)
    # A refusal resets what an earlier lookup left in the caller's scope (<Name>_DIR, a true
    # <Name>_FOUND), which CMake would otherwise take for the answer.
    _mud_propagate()
    _mud_continued("${_mud_name}")
    return()
  endif()
  # CMake's own command, which the provider was called from: a toolchain file may have put a macro
  # in its place (vcpkg's, whose wrappers search vcpkg's folders first), and that has run already.
  set(_mud_command find_package)
  if(COMMAND _find_package)
    set(_mud_command _find_package)
  endif()
  _mud_call_code(_mud_code ${_mud_command} "${_mud_lookup}" ${_mud_args} BYPASS_PROVIDER)
  string(TOLOWER "${_mud_lookup}" _mud_lower)
  set_property(GLOBAL APPEND PROPERTY _MUD_SEARCHING "${_mud_lower}")
  if(_mud_lookup STREQUAL "PythonInterp")
    # The hook's policies remove FindPythonInterp (CMP0148), and CMake's own search would then
    # look for a config file. The library asked for the deprecated module, so it gets it.
    cmake_policy(PUSH)
    cmake_policy(SET CMP0148 OLD)
    cmake_language(EVAL CODE "${_mud_code}")
    cmake_policy(POP)
  elseif(_mud_policies STREQUAL "hook")
    cmake_language(EVAL CODE "${_mud_code}")
  else()
    if(_mud_policies STREQUAL "roots")
      string(PREPEND _mud_code "cmake_policy(SET CMP0074 NEW)\ncmake_policy(SET CMP0144 NEW)\n")
    endif()
    # Without this function's own policies those of the lookup are in force, and the macro records
    # them; the hook's are put back for what follows. They cannot be put back after the search
    # instead: one that stops the configure would leave the function without a policy scope, which
    # CMake reports as an error of its own.
    cmake_policy(POP)
    macro(_mud_as_caller)
      cmake_language(EVAL CODE "${_mud_code}")
    endmacro()
    cmake_policy(PUSH)
    cmake_policy(VERSION 3.28...4.5)
    _mud_as_caller()
  endif()
  _mud_searched()
  _mud_find_end("${_mud_name}")
  _mud_propagate()
  _mud_continued("${_mud_name}")
endfunction()

cmake_language(SET_DEPENDENCY_PROVIDER _mud_provide_dependency
  SUPPORTED_METHODS FIND_PACKAGE FETCHCONTENT_MAKEAVAILABLE_SERIAL)
# The FETCHCONTENT_SOURCE_DIR_<NAME> cache entries of the last configure's in-tree libraries: a
# FetchContent request finds the provider only while its variable is empty, and this configure
# gives each one again. One that names another folder now was given on the command line.
foreach(_mud_v IN LISTS _MUD_IN_TREE_SOURCE_VARS)
  if("${${_mud_v}}" STREQUAL "${_MUD_IN_TREE_${_mud_v}}")
    unset(${_mud_v} CACHE)
  endif()
  unset(_MUD_IN_TREE_${_mud_v} CACHE)
endforeach()
unset(_MUD_IN_TREE_SOURCE_VARS CACHE)
# Lets the project side check that this file really ran.
set_property(GLOBAL PROPERTY MUD_HOOK_LOADED TRUE)

# --- The machine's files under the platform roots ---------------------------------------------

# On Linux /usr holds every installed development package beside the platform. A find_library,
# find_path or find_file that finds there a library or header that is not the platform's gets
# "not found", so that an optional feature is off, as on a machine without the package. What
# the commands cannot see (a bare -l, a check_include_file) is left to the leak checks. An open
# configure refuses none of that: there the lists only judge what a store entry names.
get_property(_mud_platform GLOBAL PROPERTY _MUD_STATE_MUD_PLATFORM_ROOTS)
if(_mud_platform)
  # Whether `name` is one of the names in the list `list`; '*' at the end of one stands for any
  # ending.
  function(_mud_platform_name out name list)
    if(name IN_LIST ${list})
      set(${out} TRUE PARENT_SCOPE)
      return()
    endif()
    # The hundreds of whole names were compared by that one command.
    set(patterns "${${list}}")
    list(FILTER patterns INCLUDE REGEX "[*]$")
    foreach(pattern IN LISTS patterns)
      string(REGEX REPLACE "[*]$" "" stem "${pattern}")
      string(FIND "${name}" "${stem}" at)
      if(at EQUAL 0)
        set(${out} TRUE PARENT_SCOPE)
        return()
      endif()
    endforeach()
    set(${out} FALSE PARENT_SCOPE)
  endfunction()

  # The name -l takes for a library file: libbrotlidec.so.1 gives brotlidec.
  function(_mud_library_name out file)
    get_filename_component(name "${file}" NAME)
    if(name MATCHES "^(.*)[.]so([.].*)?$")
      set(name "${CMAKE_MATCH_1}")
    else()
      string(REGEX REPLACE "([.][0-9]+)+$" "" name "${name}")
      string(REGEX REPLACE "[.](a|so)$" "" name "${name}")
    endif()
    string(REGEX REPLACE "^lib(.)" "\\1" name "${name}")
    set(${out} "${name}" PARENT_SCOPE)
  endfunction()

  # Why the file `path` lies under a platform root and is not the platform's, or empty.
  function(_mud_not_platform out path)
    set(${out} "" PARENT_SCOPE)
    if(NOT IS_ABSOLUTE "${path}" OR NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
      return()
    endif()
    file(REAL_PATH "${path}" real)
    set(under FALSE)
    foreach(root IN LISTS MUD_PLATFORM_ROOTS)
      cmake_path(IS_PREFIX root "${path}" NORMALIZE as_given)
      cmake_path(IS_PREFIX root "${real}" NORMALIZE as_real)
      if(as_given OR as_real)
        set(under TRUE)
      endif()
    endforeach()
    if(NOT under)
      return()
    endif()
    get_filename_component(name "${path}" NAME)
    if(name MATCHES "[.](a|so)$" OR name MATCHES "[.]so[.]")
      foreach(file IN ITEMS "${path}" "${real}")
        _mud_library_name(library "${file}")
        _mud_platform_name(ok "${library}" MUD_PLATFORM_LIBRARIES)
        if(NOT ok)
          set(${out} "the library ${library} is not the platform's" PARENT_SCOPE)
          return()
        endif()
      endforeach()
      return()
    endif()
    # A header, by the first part of its path below an include folder and a multiarch folder.
    foreach(root IN LISTS MUD_PLATFORM_ROOTS)
      set(include "${root}/include")
      cmake_path(IS_PREFIX include "${path}" NORMALIZE inside)
      if(NOT inside)
        continue()
      endif()
      cmake_path(RELATIVE_PATH path BASE_DIRECTORY "${include}" OUTPUT_VARIABLE relative)
      string(REPLACE "/" ";" parts "${relative}")
      list(LENGTH parts count)
      list(GET parts 0 first)
      if(first MATCHES "-linux-" AND count GREATER 1)
        list(GET parts 1 first)
      endif()
      _mud_platform_name(ok "${first}" MUD_PLATFORM_HEADERS)
      if(NOT ok)
        set(${out} "the header ${relative} is not the platform's" PARENT_SCOPE)
      endif()
      return()
    endforeach()
  endfunction()

  # After find_<kind>(<var> ARGN), ARGN encoded: "not found" when what it found is not the
  # platform's. For a path, the files judged are the names it looked for, in the folder it found.
  function(_mud_judge_found kind var)
    # Inside a lookup left to the machine, what it finds is the machine's to give.
    get_property(machine GLOBAL PROPERTY _MUD_MACHINE_DEPTH)
    if(machine GREATER 0)
      return()
    endif()
    foreach(list IN ITEMS ROOTS LIBRARIES HEADERS)
      get_property(MUD_PLATFORM_${list} GLOBAL PROPERTY _MUD_STATE_MUD_PLATFORM_${list})
    endforeach()
    set(value "${${var}}")
    if(NOT value OR value MATCHES "-NOTFOUND$")
      return()
    endif()
    set(files "${value}")
    if(kind STREQUAL "path")
      set(keywords HINTS PATHS PATH_SUFFIXES DOC NO_CACHE REQUIRED NO_DEFAULT_PATH
        NO_PACKAGE_ROOT_PATH NO_CMAKE_PATH NO_CMAKE_ENVIRONMENT_PATH NO_SYSTEM_ENVIRONMENT_PATH
        NO_CMAKE_SYSTEM_PATH NO_CMAKE_INSTALL_PREFIX CMAKE_FIND_ROOT_PATH_BOTH
        ONLY_CMAKE_FIND_ROOT_PATH NO_CMAKE_FIND_ROOT_PATH REGISTRY_VIEW VALIDATOR)
      set(names "")
      list(GET ARGN 0 first)
      if(first STREQUAL "NAMES")
        list(SUBLIST ARGN 1 -1 rest)
        foreach(arg IN LISTS rest)
          if(arg IN_LIST keywords)
            break()
          endif()
          list(APPEND names "${arg}")
        endforeach()
      else()
        set(names "${first}")
      endif()
      set(files "")
      foreach(name IN LISTS names)
        _mud_decode(name "${name}")
        if(EXISTS "${value}/${name}")
          list(APPEND files "${value}/${name}")
        endif()
      endforeach()
    endif()
    foreach(file IN LISTS files)
      _mud_not_platform(why "${file}")
      if(why)
        message(STATUS "mud: ${var} is not found: ${file}: ${why}")
        if("NO_CACHE" IN_LIST ARGN)
          set(${var} "${var}-NOTFOUND" PARENT_SCOPE)
        else()
          get_property(type CACHE "${var}" PROPERTY TYPE)
          get_property(doc CACHE "${var}" PROPERTY HELPSTRING)
          if(NOT type)
            set(type FILEPATH)
          endif()
          set(${var} "${var}-NOTFOUND" CACHE ${type} "${doc}" FORCE)
          if("${${var}}" STREQUAL "${value}")
            # A variable of the library's hides the cache entry.
            set(${var} "${var}-NOTFOUND" PARENT_SCOPE)
          endif()
        endif()
        return()
      endif()
    endforeach()
  endfunction()

endif()
if(_mud_open)
  set(_mud_platform "")
endif()

# --- The project's own find_library and kin, left to the machine --------------------------------

# A find_library, find_path, find_file or find_program call of the project outside any
# find_package whose result variable [cmake] variables-from-machine lists, and that mud's
# restricted search leaves not found, searches again as CMake does without mud (interception.md,
# "Left to the machine"). In mud init's observing configure every variable is listed, and those
# found only so are recorded. Runs in the command's scope: `_mud_var` and `_mud_code` are its.
get_property(_mud_machine_variables GLOBAL PROPERTY _MUD_STATE_MUD_MACHINE_VARIABLES)
if(_mud_machine_variables)
  # Whether this call for `var` is one of those: the project's own, not one of CMake's modules
  # (CMAKE_INSTALL_NAME_TOOL), nor one that pkg_check_modules makes for a module's libraries, which
  # pkg-config-from-machine covers.
  function(_mud_machine_listed out var)
    set(${out} FALSE PARENT_SCOPE)
    get_property(listed GLOBAL PROPERTY _MUD_STATE_MUD_MACHINE_VARIABLES)
    get_property(in_lookup GLOBAL PROPERTY _MUD_DEPTH)
    cmake_path(IS_PREFIX CMAKE_ROOT "${CMAKE_CURRENT_LIST_FILE}" NORMALIZE cmake_own)
    if(cmake_own OR NOT in_lookup EQUAL 0 OR var MATCHES "^(_?CMAKE_|pkgcfg_lib_)")
      return()
    endif()
    foreach(pattern IN LISTS listed)
      if(pattern MATCHES "^(.*)[*]$")
        string(LENGTH "${CMAKE_MATCH_1}" length)
        string(SUBSTRING "${var}" 0 ${length} head)
        if(head STREQUAL CMAKE_MATCH_1)
          set(${out} TRUE PARENT_SCOPE)
        endif()
      elseif(var STREQUAL pattern)
        set(${out} TRUE PARENT_SCOPE)
      endif()
    endforeach()
  endfunction()

  # The search of the machine, with the arguments as the caller wrote them.
  macro(_mud_find_machine kind)
    if(_mud_is_listed AND
        ("${${_mud_var}}" STREQUAL "" OR "${${_mud_var}}" MATCHES "-NOTFOUND$"))
      _mud_call_code(_mud_code _find_${kind} ${_mud_given} ${_mud_rest})
      # In this command's scope only: the caller's restrictions are untouched.
      get_property(_mud_open GLOBAL PROPERTY _MUD_OPEN_VARIABLES)
      foreach(_mud_v IN LISTS _mud_open)
        unset(${_mud_v})
      endforeach()
      _mud_machine_env_enter()
      _mud_as_caller()
      _mud_machine_env_leave()
      get_property(_mud_observe GLOBAL PROPERTY _MUD_STATE_MUD_OBSERVE)
      if(_mud_observe AND NOT "${${_mud_var}}" STREQUAL "" AND
          NOT "${${_mud_var}}" MATCHES "-NOTFOUND$")
        file(APPEND "${MUD_HOOK_DIR}/machine-variables.txt" "${_mud_var}=${${_mud_var}}\n")
      endif()
    endif()
  endmacro()
endif()

# A static library of the store brings along what it needs through its target: SDL2 the libraries of
# Windows, or macOS's frameworks, that it calls. A project that finds the library's file, or whose
# own Find module makes a target of it, knows nothing of that: the machine's copy was shared, and
# had it inside. So once all targets are made, one that links such a file links the store's target
# too, for what that links (wrapped.md, "What a static library needs").
function(_mud_link_needs)
  get_property(MUD_PACKAGES GLOBAL PROPERTY _MUD_STATE_MUD_PACKAGES)
  # The files of the store's libraries, each with a target that has it and names what it needs.
  get_property(count GLOBAL PROPERTY _MUD_STATE_MUD_PACKAGES)
  list(LENGTH count count)
  set(files "")
  set(owners "")
  while(count GREATER 0)
    math(EXPR count "${count} - 1")
    get_property(targets GLOBAL PROPERTY _MUD_PKG_${count}_TARGETS)
    foreach(target IN LISTS targets)
      if(NOT TARGET "${target}") # loaded in another directory
        continue()
      endif()
      get_target_property(needs "${target}" INTERFACE_LINK_LIBRARIES)
      _mud_locations(locations "${target}")
      if(needs AND locations)
        foreach(file IN LISTS locations)
          list(APPEND files "${file}")
          list(APPEND owners "${target}")
        endforeach()
      endif()
    endforeach()
    _mud_static_definitions(definitions_${count} ${count})
    get_property(prefix_${count} GLOBAL PROPERTY _MUD_STATE_MUD_PKG_${count}_PREFIX)
  endwhile()
  # What the headers of a static library ask for (_mud_static_definitions), of one linked by file.
  list(LENGTH MUD_PACKAGES count)
  while(count GREATER 0)
    math(EXPR count "${count} - 1")
    if(NOT definitions_${count})
      continue()
    endif()
    foreach(target IN LISTS ARGN)
      get_target_property(imported "${target}" IMPORTED)
      get_target_property(type "${target}" TYPE)
      get_target_property(links "${target}" LINK_LIBRARIES)
      if(imported OR type MATCHES "^(INTERFACE_LIBRARY|UTILITY)$" OR NOT links)
        continue()
      endif()
      string(FIND "${links}" "${prefix_${count}}/" at)
      if(at GREATER -1)
        target_compile_definitions("${target}" PRIVATE ${definitions_${count}})
      endif()
    endforeach()
  endwhile()
  if(NOT files)
    return()
  endif()
  foreach(target IN LISTS ARGN)
    get_target_property(imported "${target}" IMPORTED)
    get_target_property(type "${target}" TYPE)
    set(properties INTERFACE_LINK_LIBRARIES)
    set(own "")
    if(imported)
      _mud_locations(own "${target}")
    elseif(NOT type STREQUAL "INTERFACE_LIBRARY")
      list(APPEND properties LINK_LIBRARIES)
    endif()
    foreach(property IN LISTS properties)
      get_target_property(links "${target}" ${property})
      if(NOT links)
        set(links "")
      endif()
      set(named "${links};${own}")
      foreach(file owner IN ZIP_LISTS files owners)
        string(FIND "${named}" "${file}" at)
        if(at GREATER -1 AND NOT owner STREQUAL target AND NOT owner IN_LIST links AND
            NOT "$<LINK_ONLY:${owner}>" IN_LIST links)
          list(APPEND links "$<LINK_ONLY:${owner}>")
          set_property(TARGET "${target}" APPEND PROPERTY ${property} "$<LINK_ONLY:${owner}>")
        endif()
      endforeach()
    endforeach()
  endforeach()
endfunction()

# The definitions that the users of store entry `pkg` need because it is static, as its .pc files
# say in Cflags.private: with Visual C++ libarchive's header takes its functions from a DLL without
# LIBARCHIVE_STATIC. A CMake package of the library's own gives them by itself; the targets of a Find
# module, which knows the shared library's files as well, do not.
function(_mud_static_definitions out pkg)
  get_property(prefix GLOBAL PROPERTY _MUD_STATE_MUD_PKG_${pkg}_PREFIX)
  set(definitions "")
  file(GLOB dlls "${prefix}/bin/*.dll")
  if(NOT dlls)
    file(GLOB modules "${prefix}/lib/pkgconfig/*.pc" "${prefix}/share/pkgconfig/*.pc")
    foreach(module IN LISTS modules)
      file(STRINGS "${module}" lines REGEX "^Cflags[.]private:")
      string(REGEX MATCHALL "-D[A-Za-z_][A-Za-z0-9_]*(=[A-Za-z0-9_]+)?" flags "${lines}")
      foreach(flag IN LISTS flags)
        string(SUBSTRING "${flag}" 2 -1 flag)
        list(APPEND definitions "${flag}")
      endforeach()
    endforeach()
    list(REMOVE_DUPLICATES definitions)
  endif()
  set(${out} "${definitions}" PARENT_SCOPE)
endfunction()

# The files of an imported library, for each of its configurations.
function(_mud_locations out target)
  set(files "")
  get_target_property(imported "${target}" IMPORTED)
  get_target_property(type "${target}" TYPE)
  if(imported AND NOT type STREQUAL "INTERFACE_LIBRARY")
    get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
    set(properties IMPORTED_LOCATION)
    if(configs)
      list(TRANSFORM configs TOUPPER)
      list(TRANSFORM configs PREPEND IMPORTED_LOCATION_)
      list(APPEND properties ${configs})
    endif()
    if(CMAKE_HOST_WIN32) # a DLL's import library
      string(REPLACE "IMPORTED_LOCATION" "IMPORTED_IMPLIB" implibs "${properties}")
      list(APPEND properties ${implibs})
    endif()
    foreach(property IN LISTS properties)
      get_target_property(file "${target}" ${property})
      if(file)
        list(APPEND files "${file}")
      endif()
    endforeach()
  endif()
  set(${out} "${files}" PARENT_SCOPE)
endfunction()

# At the end of the project's configure: every target of its own. One that its own Find module made
# was seen to when the lookup ended.
function(_mud_link_all_needs)
  _mud_directories(directories)
  get_property(count GLOBAL PROPERTY _MUD_STATE_MUD_PACKAGES)
  list(LENGTH count count)
  set(store_targets "")
  while(count GREATER 0)
    math(EXPR count "${count} - 1")
    get_property(targets GLOBAL PROPERTY _MUD_PKG_${count}_TARGETS)
    list(APPEND store_targets ${targets})
  endwhile()
  foreach(dir IN LISTS directories)
    get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
    get_property(imported DIRECTORY "${dir}" PROPERTY IMPORTED_TARGETS)
    foreach(target IN LISTS imported)
      if(TARGET "${target}" AND NOT target IN_LIST store_targets)
        list(APPEND targets "${target}")
      endif()
    endforeach()
    _mud_link_needs(${targets})
  endforeach()
endfunction()
get_property(_mud_project GLOBAL PROPERTY _MUD_STATE_MUD_PROJECT)
if(_mud_project)
  _mud_at_end(_mud_link_all_needs)
endif()
unset(_mud_project)

# In an open configure that has dependencies, a find_library, find_path or find_file call looks for
# its names in the dependencies' folders alone first, and as written after that (interception.md,
# "An open configure"): CMake itself looks for the first name everywhere before the second, and a
# project that sets CMAKE_PREFIX_PATH loses mud's. Before them come the folders of the project's
# own that the call names: a copy the project brings along is not replaced. `out` is the code of
# those first calls, empty for a call that names the only folders it wants, unless a Find module of
# the project's makes it for a library of the store, or is CMake's own.
get_property(_mud_store GLOBAL PROPERTY _MUD_STATE_MUD_STORE_PREFIXES)
if(_mud_store)
  function(_mud_store_call out kind var)
    set(${out} "" PARENT_SCOPE)
    if(ARGC LESS 4 OR var MATCHES "^_?CMAKE_")
      return()
    endif()
    if("NO_DEFAULT_PATH" IN_LIST ARGN)
      _mud_in_free_lookup(free)
      if(NOT free)
        return()
      endif()
    endif()
    set(items ${ARGN})
    list(GET items 0 first)
    _mud_encode(kept "${var}")
    set(keep FALSE)
    set(folders "")
    set(in_folders FALSE)
    if(NOT first STREQUAL "NAMES")
      # The short form: one name, then folders.
      list(POP_FRONT items)
      list(APPEND kept NAMES "${first}")
      set(in_folders TRUE)
    endif()
    foreach(item IN LISTS items)
      if(item MATCHES "^(NAMES|PATH_SUFFIXES|DOC|VALIDATOR)$")
        set(keep TRUE)
        set(in_folders FALSE)
        list(APPEND kept "${item}")
      elseif(item MATCHES "^(NAMES_PER_DIR|NO_CACHE)$")
        set(keep FALSE)
        set(in_folders FALSE)
        list(APPEND kept "${item}")
      elseif(item MATCHES "^(HINTS|PATHS)$")
        set(keep FALSE)
        set(in_folders TRUE)
      elseif(item MATCHES "^(REQUIRED|OPTIONAL|REGISTRY_VIEW|NO_[A-Z_]+|CMAKE_FIND_ROOT_PATH_BOTH|ONLY_CMAKE_FIND_ROOT_PATH)$")
        set(keep FALSE)
        set(in_folders FALSE)
      elseif(keep)
        list(APPEND kept "${item}")
      elseif(in_folders)
        list(APPEND folders "${item}")
      endif()
    endforeach()
    set(folder include)
    if(kind STREQUAL "library")
      set(folder lib)
    endif()
    list(APPEND kept PATHS)
    get_property(prefixes GLOBAL PROPERTY _MUD_STATE_MUD_STORE_PREFIXES)
    set(brought "")
    foreach(dir IN LISTS folders)
      _mud_decode(dir "${dir}")
      get_filename_component(dir "${dir}" ABSOLUTE)
      if(IS_DIRECTORY "${dir}")
        _mud_project_path(own "${dir}" ${prefixes})
        if(own)
          _mud_encode(dir "${dir}")
          list(APPEND brought "${dir}")
        endif()
      endif()
    endforeach()
    set(before "")
    if(brought)
      _mud_call_code(before _find_${kind} ${kept} ${brought} NO_DEFAULT_PATH)
      string(APPEND before "\n")
    endif()
    foreach(prefix IN LISTS prefixes)
      _mud_encode(prefix "${prefix}/${folder}")
      list(APPEND kept "${prefix}")
    endforeach()
    _mud_call_code(code _find_${kind} ${kept} NO_DEFAULT_PATH)
    set(${out} "${before}${code}" PARENT_SCOPE)
  endfunction()
endif()

# In the project's own configure, a call of the project's left not found is recorded, with the
# names it looked for, so that mud can say which library would answer it (wrapped.md, "Lookups
# answered not found"): `missing.txt` in the hook folder, one "<kind>\t<variable>\t<names>" line
# each.
# Not in an open configure: CMake's configure log has them there.
# In a dependency's, where the platform is made of packages (Linux), each find_library of its own
# files is, also inside its find modules (interception.md, "What the platform lacks").
get_property(_mud_record GLOBAL PROPERTY _MUD_STATE_MUD_PROJECT)
set(_mud_lacks FALSE)
if(_mud_platform AND NOT _mud_record)
  set(_mud_lacks TRUE)
endif()
if(_mud_open)
  set(_mud_record FALSE)
endif()
unset(_mud_open)
if(_mud_record OR _mud_lacks)
  macro(_mud_find_record kind)
    get_property(_mud_in_lookup GLOBAL PROPERTY _MUD_DEPTH)
    get_property(_mud_in_project GLOBAL PROPERTY _MUD_STATE_MUD_PROJECT)
    if(NOT _mud_in_project)
      _mud_own_trees(_mud_trees SOURCE)
      foreach(_mud_tree IN LISTS _mud_trees)
        cmake_path(IS_PREFIX _mud_tree "${CMAKE_CURRENT_LIST_FILE}" NORMALIZE _mud_own_file)
        if(_mud_own_file)
          break()
        endif()
      endforeach()
      if(_mud_own_file)
        set(_mud_in_lookup 0)
      else()
        set(_mud_in_lookup -1)
      endif()
    endif()
    if(_mud_in_lookup EQUAL 0 AND NOT _mud_var MATCHES "^_?CMAKE_" AND
        NOT _mud_var MATCHES "^(pkgcfg_lib_|MUD_FOUND_)" AND
        ("${${_mud_var}}" STREQUAL "" OR "${${_mud_var}}" MATCHES "-NOTFOUND$"))
      cmake_path(IS_PREFIX CMAKE_ROOT "${CMAKE_CURRENT_LIST_FILE}" NORMALIZE _mud_cmake_own)
      if(NOT _mud_cmake_own)
        # The names: those after NAMES, else the first argument.
        _mud_decode_list(_mud_items ${_mud_rest})
        set(_mud_names "")
        set(_mud_in_names FALSE)
        set(_mud_first TRUE)
        foreach(_mud_item IN LISTS _mud_items)
          if(_mud_first AND NOT _mud_item STREQUAL "NAMES")
            set(_mud_names "${_mud_item}")
            break()
          endif()
          set(_mud_first FALSE)
          if(_mud_item STREQUAL "NAMES")
            set(_mud_in_names TRUE)
          elseif(_mud_item MATCHES "^(HINTS|PATHS|PATH_SUFFIXES|DOC|NO_CACHE|REQUIRED|NAMES_PER_DIR|VALIDATOR|REGISTRY_VIEW|NO_[A-Z_]+|CMAKE_FIND_ROOT_PATH_BOTH|ONLY_CMAKE_FIND_ROOT_PATH)$")
            break()
          elseif(_mud_in_names)
            list(APPEND _mud_names "${_mud_item}")
          endif()
        endforeach()
        string(REPLACE "\t" " " _mud_names "${_mud_names}")
        string(REPLACE "\n" " " _mud_names "${_mud_names}")
        file(APPEND "${MUD_HOOK_DIR}/missing.txt" "${kind}\t${_mud_var}\t${_mud_names}\n")
      endif()
    endif()
  endmacro()
endif()

if(_mud_platform OR _mud_machine_variables OR _mud_record OR _mud_store)
  # Whether a plain variable named `_mud_v` is set, and not only a cache entry, which it would hide.
  function(_mud_plain_variable _mud_out _mud_v)
    set(${_mud_out} FALSE PARENT_SCOPE)
    if(NOT DEFINED ${_mud_v})
      return()
    endif()
    if(DEFINED CACHE{${_mud_v}} AND "${${_mud_v}}" STREQUAL "$CACHE{${_mud_v}}")
      # The same value: a mark put into the cache entry is read back only without a variable.
      set(_mud_value "$CACHE{${_mud_v}}")
      set_property(CACHE "${_mud_v}" PROPERTY VALUE "_mud_mark")
      set(_mud_read "${${_mud_v}}")
      set_property(CACHE "${_mud_v}" PROPERTY VALUE "${_mud_value}")
      if(_mud_read STREQUAL "_mud_mark")
        return()
      endif()
    endif()
    set(${_mud_out} TRUE PARENT_SCOPE)
  endfunction()

  # The commands themselves. Each passes its arguments on exactly as written, none of them ever
  # read as code: each is a bracket argument whose closing bracket it does not contain. They are
  # read only as encoded items: a list of them as written splits wrongly after an unbalanced ']'.
  # CMake's own command runs under the policies of the call (_mud_as_caller), and what it does to
  # a plain variable the caller has of that name, which hides the cache entry it writes, is done
  # to the caller's: `set(LIB "LIB-NOTFOUND")` before each find_library of a loop.
  set(_mud_kinds library path file)
  if(_mud_machine_variables OR _mud_record)
    list(APPEND _mud_kinds program)
  endif()
  foreach(_mud_kind IN LISTS _mud_kinds)
    set(_mud_judge "")
    if(_mud_platform AND NOT _mud_kind STREQUAL "program")
      set(_mud_judge "_mud_judge_found(${_mud_kind} \"\${_mud_var}\" \${_mud_rest})")
    endif()
    set(_mud_again "")
    set(_mud_optional "")
    if(_mud_machine_variables)
      # The first search is not the last: a REQUIRED that it does not meet must not stop there.
      set(_mud_optional "_mud_machine_listed(_mud_is_listed \"\${_mud_var}\")
        if(_mud_is_listed)
          list(REMOVE_ITEM _mud_wanted REQUIRED)
        endif()")
      set(_mud_again "_mud_find_machine(${_mud_kind})")
    endif()
    if(_mud_record OR (_mud_lacks AND _mud_kind STREQUAL "library"))
      string(APPEND _mud_again "\n_mud_find_record(${_mud_kind})")
    endif()
    set(_mud_first "")
    if(_mud_store)
      set(_mud_first "_mud_store_call(_mud_code ${_mud_kind} \"\${_mud_var}\" \${_mud_rest})
        _mud_as_caller()")
    endif()
    cmake_language(EVAL CODE "
      function(find_${_mud_kind} _mud_var)
        # Without this function's own policies those of the call are in force, and the macro
        # records them; the hook's are put back for what follows.
        cmake_policy(POP)
        macro(_mud_as_caller)
          cmake_language(EVAL CODE \"\${_mud_code}\")
        endmacro()
        cmake_policy(PUSH)
        cmake_policy(VERSION 3.28...4.5)
        _mud_encode(_mud_given \"\${_mud_var}\")
        set(_mud_rest \"\")
        if(ARGC GREATER 1)
          math(EXPR _mud_last \"\${ARGC} - 1\")
          foreach(_mud_i RANGE 1 \${_mud_last})
            _mud_encode(_mud_arg \"\${ARGV\${_mud_i}}\")
            list(APPEND _mud_rest \"\${_mud_arg}\")
          endforeach()
        endif()
        _mud_plain_variable(_mud_was_plain \"\${_mud_var}\")
        ${_mud_first}
        set(_mud_wanted \"\${_mud_rest}\")
        ${_mud_optional}
        _mud_call_code(_mud_code _find_${_mud_kind} \${_mud_given} \${_mud_wanted})
        _mud_as_caller()
        ${_mud_judge}
        ${_mud_again}
        if(\"NO_CACHE\" IN_LIST _mud_rest)
          set(\${_mud_var} \"\${\${_mud_var}}\" PARENT_SCOPE)
        elseif(_mud_was_plain)
          _mud_plain_variable(_mud_is_plain \"\${_mud_var}\")
          if(_mud_is_plain)
            set(\${_mud_var} \"\${\${_mud_var}}\" PARENT_SCOPE)
          else()
            unset(\${_mud_var} PARENT_SCOPE)
          endif()
        endif()
      endfunction()")
  endforeach()
  unset(_mud_kind)
  unset(_mud_kinds)
  unset(_mud_judge)
  unset(_mud_again)
  unset(_mud_optional)
  unset(_mud_first)
endif()
unset(_mud_platform)
unset(_mud_machine_variables)
unset(_mud_record)
unset(_mud_lacks)
unset(_mud_store)

cmake_policy(POP)
