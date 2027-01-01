# The second half of filling in the files that have @GIT_COMMIT@ (docs/contracts/generated-cmake.md,
# "Files that are filled in"), run by the build as
#   cmake -DPROJECT=<folder> -DFOLDER=<folder> -DFILES=<files> -DDEPFILE=<file> -P mud-commit.cmake
# The configure has filled in all else, into <FOLDER>/<file>.in. What git's own files say is read from
# them, so that no git has to be on the PATH of the build; the depfile names those that change with the
# commit. So Ninja runs this again after a commit or a checkout, and no source is compiled again when
# the commit is the same.

set(GIT_COMMIT "unknown")
set(read "${PROJECT}") # until there is a .git in it
set(folder "${PROJECT}")
while(NOT EXISTS "${folder}/.git")
  cmake_path(GET folder PARENT_PATH parent)
  if(parent STREQUAL folder)
    break()
  endif()
  set(folder "${parent}")
endwhile()

if(EXISTS "${folder}/.git")
  set(git "${folder}/.git")
  if(NOT IS_DIRECTORY "${git}") # of a worktree or a submodule: a file that says where the folder is
    file(READ "${git}" git)
    string(REGEX REPLACE "^gitdir: ([^\r\n]+).*$" "\\1" git "${git}")
    cmake_path(ABSOLUTE_PATH git BASE_DIRECTORY "${folder}" NORMALIZE)
  endif()
  set(common "${git}") # where the branches are
  if(EXISTS "${git}/commondir")
    file(STRINGS "${git}/commondir" common LIMIT_COUNT 1)
    cmake_path(ABSOLUTE_PATH common BASE_DIRECTORY "${git}" NORMALIZE)
  endif()
  set(head "")
  if(EXISTS "${git}/HEAD")
    set(read "${git}/HEAD")
    file(STRINGS "${git}/HEAD" head LIMIT_COUNT 1)
  endif()
  if(head MATCHES "^ref: (.+)$")
    set(ref "${CMAKE_MATCH_1}")
    set(head "")
    if(EXISTS "${common}/reftable") # which git alone reads
      list(APPEND read "${common}/reftable/tables.list")
      execute_process(COMMAND git -c core.fsmonitor=false "--git-dir=${git}" rev-parse --verify HEAD
        OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    elseif(EXISTS "${common}/${ref}")
      list(APPEND read "${common}/${ref}")
      file(STRINGS "${common}/${ref}" head LIMIT_COUNT 1)
    else()
      # Packed with others into one file. The next commit makes the branch a file of its own again,
      # in the nearest folder that is there.
      set(at "${common}/${ref}")
      while(NOT EXISTS "${at}")
        cmake_path(GET at PARENT_PATH at)
      endwhile()
      list(APPEND read "${at}")
      if(EXISTS "${common}/packed-refs")
        list(APPEND read "${common}/packed-refs")
        file(STRINGS "${common}/packed-refs" lines)
        foreach(line IN LISTS lines)
          if(line MATCHES "^([0-9a-f]+) (.+)$" AND CMAKE_MATCH_2 STREQUAL ref)
            string(REGEX REPLACE " .*$" "" head "${line}")
          endif()
        endforeach()
      endif()
    endif()
  endif()
  if(head MATCHES "^[0-9a-f]+$")
    set(GIT_COMMIT "${head}")
  endif()
endif()

set(written "")
foreach(file IN LISTS FILES)
  configure_file("${FOLDER}/${file}.in" "${FOLDER}/${file}" @ONLY)
  list(APPEND written "${FOLDER}/${file}")
endforeach()
# A path as a depfile has it.
foreach(list written read)
  list(TRANSFORM ${list} REPLACE "([ #])" "\\\\\\1")
  list(TRANSFORM ${list} REPLACE "[$]" "$$")
  list(JOIN ${list} " " ${list})
endforeach()
file(WRITE "${DEPFILE}" "${written}: ${read}\n")
