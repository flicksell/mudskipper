cmake_minimum_required(VERSION 3.28)
project(fetch_urls LANGUAGES NONE)
include(FetchContent)
# The table of index.md, "URL normalisation".
set(urls
  https://github.com/fmtlib/fmt
  https://github.com/fmtlib/fmt.git
  HTTPS://GitHub.com/FmtLib/FMT
  git@github.com:fmtlib/fmt.git
  ssh://git@github.com/fmtlib/fmt
  https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz
  https://github.com/fmtlib/fmt/releases/download/12.2.1/fmt-12.2.1.zip
  https://git.example.com:8443/team/lib.git
  https://gitlab.xiph.org/xiph/ogg.git
  https://zlib.net/zlib-1.3.2.tar.gz
  file:///tmp/Libs/Alpha.git/
  /tmp/Libs/Alpha
  C:/Libs/Alpha
  https://gnupg.org/ftp/gcrypt/libgcrypt/libgcrypt-1.12.5.tar.bz2
  https://gnupg.org/ftp/gcrypt/libgpg-error/libgpg-error-1.62.tar.bz2
  https://gitlab.freedesktop.org/xorg/lib/libx11/-/archive/1.8/libx11-1.8.tar.gz)
set(i 0)
foreach(url IN LISTS urls)
  math(EXPR i "${i} + 1")
  if(url MATCHES "^(https://github.com/fmtlib/fmt/|https://zlib.net/|https://gnupg.org/)|/-/archive/")
    FetchContent_Declare(u${i} URL "${url}")
  else()
    FetchContent_Declare(u${i} GIT_REPOSITORY "${url}" GIT_TAG main)
  endif()
  FetchContent_MakeAvailable(u${i})
  message(STATUS "R ${url} -> ${u${i}_SOURCE_DIR}")
endforeach()
