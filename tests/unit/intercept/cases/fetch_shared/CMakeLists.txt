cmake_minimum_required(VERSION 3.28)
project(fetch_shared LANGUAGES NONE)
include(FetchContent)
# Two packages share https://github.com/example/msg: c's tags start `c-`, cxx's `cpp-`.
FetchContent_Declare(anything GIT_REPOSITORY https://github.com/example/msg.git GIT_TAG c-6.1.0)
FetchContent_Declare(other GIT_REPOSITORY https://github.com/example/msg GIT_TAG cpp-7.0.0)
# A commit says nothing: the name does.
FetchContent_Declare(MsgCxx GIT_REPOSITORY https://github.com/example/msg
  GIT_TAG 0123456789abcdef0123456789abcdef01234567)
FetchContent_Declare(Alone GIT_REPOSITORY https://github.com/example/alone GIT_TAG v1.0)
foreach(name anything other MsgCxx Alone)
  FetchContent_MakeAvailable(${name})
  string(TOLOWER "${name}" lower)
  message(STATUS "R ${name} -> ${${lower}_SOURCE_DIR}")
endforeach()
if(REFUSE)
  FetchContent_Declare(neither GIT_REPOSITORY https://github.com/example/msg GIT_TAG v2.0)
  FetchContent_MakeAvailable(neither)
endif()
