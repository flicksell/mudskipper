#!/bin/sh
# usage: run.sh <work dir>   (outside the repository)
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
W=$1/q5; mkdir -p "$W"
NINJA=$(command -v ninja)  # with the restrictions on, CMake cannot find Ninja on PATH by itself
CC=$(xcrun --find clang); CXX=$(xcrun --find clang++); SDK=$(xcrun --show-sdk-path)
base="set(CMAKE_C_COMPILER \"$CC\")
set(CMAKE_CXX_COMPILER \"$CXX\")
set(CMAKE_OSX_SYSROOT \"$SDK\" CACHE PATH \"\")"
draft="$base
set(CMAKE_FIND_USE_PACKAGE_REGISTRY OFF)
set(CMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY OFF)
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH OFF)
set(CMAKE_IGNORE_PREFIX_PATH \"/usr/local;/opt/homebrew;/opt/local\")"
# Proposed additions.
extra="$draft
set(CMAKE_FIND_USE_CMAKE_ENVIRONMENT_PATH OFF)
set(CMAKE_IGNORE_PATH \"/Library/Frameworks;/opt/homebrew/Frameworks;$HOME/Library/Frameworks\")"
printf '%s\n' "$base" > "$W/none.cmake"
printf '%s\n' "$draft" > "$W/draft.cmake"
printf '%s\n' "$extra" > "$W/extra.cmake"
run() { # label toolchain env...
  label=$1; tc=$2; shift 2
  echo "=== $label"
  rm -rf "$W/b-$label"
  env "$@" cmake -S "$HERE" -B "$W/b-$label" -G Ninja -DCMAKE_MAKE_PROGRAM="$NINJA" -DCMAKE_TOOLCHAIN_FILE="$W/$tc.cmake" 2>&1 | grep RESULT | sed 's/^-- RESULT //'
}
HOSTILE="CMAKE_PREFIX_PATH=/opt/homebrew CMAKE_INCLUDE_PATH=/opt/homebrew/include CMAKE_LIBRARY_PATH=/opt/homebrew/lib CMAKE_PROGRAM_PATH=/opt/homebrew/bin fmt_DIR=/opt/homebrew/lib/cmake/fmt OPENSSL_ROOT_DIR=/opt/homebrew/opt/openssl@3 BZip2_ROOT=/opt/homebrew PKG_CONFIG_PATH=/opt/homebrew/lib/pkgconfig CPATH=/opt/homebrew/include LIBRARY_PATH=/opt/homebrew/lib"
run 0-no-restrictions none A=1
run 1-draft draft A=1
run 2-draft-hostile-env draft $HOSTILE
run 3-extra-hostile-env extra $HOSTILE
run 4-extra-clean-env extra A=1 CPATH= LIBRARY_PATH= PKG_CONFIG_LIBDIR="$W/empty" PKG_CONFIG_PATH=
