#!/usr/bin/env bash
# Installs or finds one compiler of the Compilers workflow (tests/e2e/compilers.json) and writes
# what test_compilers.py reads (CC, CXX, MUD_TEST_OTHER_CC, MUD_TEST_OTHER_CXX) as NAME=value
# lines to $GITHUB_ENV. MUD_SKIP=<reason> there means the machine does not have the compiler.
#
#     tests/e2e/compiler_setup.sh <kind> [arguments]
set -euo pipefail

say() { printf '%s=%s\n' "$1" "$2" >> "$GITHUB_ENV"; echo "$1=$2"; }
skip() { say MUD_SKIP "$1"; exit 0; }
compilers() { say CC "$1"; say CXX "$2"; }
other() { say MUD_TEST_OTHER_CC "$1"; say MUD_TEST_OTHER_CXX "$2"; }

apt_install() {
  sudo apt-get update -q
  sudo DEBIAN_FRONTEND=noninteractive apt-get install -yq --no-install-recommends "$@"
}

# A wrapper that makes clang++ use libc++: mud passes no flags of the user's to the compiler, so
# this (or a clang++.cfg beside the compiler) is how a project gets libc++ on Linux.
libcxx_wrapper() {
  local clang=$1 folder=$2
  mkdir -p "$folder"
  printf '#!/bin/sh\nexec %s -stdlib=libc++ "$@"\n' "$clang" > "$folder/clang++"
  chmod +x "$folder/clang++"
  echo "$folder/clang++"
}

# Visual Studio's newest install, as a path with forward slashes.
visual_studio() {
  cygpath -m "$("/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" \
    -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 \
    -property installationPath | tr -d '\r')"
}

# LLVM in C:/Program Files/LLVM, upgraded to the newest release: the STL of a newer Visual Studio
# refuses an older Clang (Visual Studio 2026's wants Clang 22: error STL1000).
newest_llvm() {
  choco upgrade llvm --no-progress -y > /dev/null
  "C:/Program Files/LLVM/bin/clang.exe" --version | head -1
}

default_cl() {
  local vs version
  vs=$(visual_studio)
  version=$(tr -d '\r\n ' < "$vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt")
  echo "$vs/VC/Tools/MSVC/$version/bin/Hostx64/x64/cl.exe"
}

kind=$1
shift
case "$kind" in
  # Linux runners: a compiler from Ubuntu's archive. apt <c> <c++> <package>...
  apt)
    cc=$1 cxx=$2
    shift 2
    apt_install "$@"
    compilers "$cc" "$cxx"
    if [[ $cc == gcc* ]]; then other clang clang++; else other gcc g++; fi
    ;;
  # Linux runners: Clang from apt.llvm.org. llvm <version|newest> [libc++]
  llvm)
    wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh
    chmod +x /tmp/llvm.sh
    version=$1
    if [[ $version == newest ]]; then
      version=$(sed -n 's/^CURRENT_LLVM_STABLE=\([0-9]*\).*/\1/p' /tmp/llvm.sh)
    fi
    sudo /tmp/llvm.sh "$version"
    # clang-scan-deps, which CMake needs for a library that builds C++20 modules (fmt).
    apt_install "clang-tools-$version"
    if [[ ${2:-} == libc++ ]]; then
      apt_install "libc++-$version-dev" "libc++abi-$version-dev"
      compilers "clang-$version" "$(libcxx_wrapper "clang++-$version" "$RUNNER_TEMP/libcxx/bin")"
    else
      compilers "clang-$version" "clang++-$version"
    fi
    other gcc g++
    ;;
  # Containers. The image's own packages; `libc++` for Clang with libc++.
  arch)
    extra=()
    if [[ $1 == clang-libc++ ]]; then extra=(libc++); fi
    pacman -Syu --noconfirm --needed gcc clang cmake ninja python git "${extra[@]}"
    case "$1" in
      gcc) compilers gcc g++; other clang clang++ ;;
      clang) compilers clang clang++; other gcc g++ ;;
      clang-libc++) compilers clang "$(libcxx_wrapper clang++ /opt/libcxx/bin)"; other gcc g++ ;;
    esac
    ;;
  alpine)
    # Ninja itself: samurai, Alpine's default `ninja`, has no `-t deps`, which mud's header
    # check runs. mud's own CMake and Ninja downloads are glibc programs, so the system's are used.
    # clang-extra-tools has clang-scan-deps, which a library building C++20 modules (fmt) needs.
    apk add --no-cache build-base clang clang-extra-tools cmake ninja-is-really-ninja python3 git
    case "$1" in
      gcc) compilers gcc g++; other clang clang++ ;;
      clang) compilers clang clang++; other gcc g++ ;;
    esac
    ;;
  # The official `gcc` image: GCC built from source in /usr/local; Debian's own GCC beside it is
  # the other compiler.
  gcc-image)
    apt-get update -q
    DEBIAN_FRONTEND=noninteractive apt-get install -yq --no-install-recommends cmake ninja-build python3 git g++
    compilers /usr/local/bin/gcc /usr/local/bin/g++
    # The image diverts /usr/bin/gcc and /usr/bin/g++ to its own; Debian's keep their versions.
    gxx=$(ls /usr/bin/g++-[0-9]* | sort -V | tail -1)
    other "${gxx/g++-/gcc-}" "$gxx"
    ;;
  # macOS runners.
  apple-clang)
    compilers clang clang++
    gxx=$(ls "$(brew --prefix)"/bin/g++-[0-9]* 2>/dev/null | sort -V | tail -1 || true)
    if [[ -n $gxx ]]; then other "${gxx/g++-/gcc-}" "$gxx"; fi
    ;;
  xcode-oldest)
    default=$(xcode-select -p)
    oldest=$(ls -d /Applications/Xcode_*.app 2>/dev/null | sort -V | head -1 || true)
    [[ -n $oldest && $(realpath "$oldest/Contents/Developer") != $(realpath "$default") ]] ||
      skip "only one Xcode on this runner"
    say DEVELOPER_DIR "$oldest/Contents/Developer"
    compilers clang clang++
    # The default Xcode's compiler, by path: another version, so another store entry.
    other "$(xcrun --find clang)" "$(xcrun --find clang++)"
    ;;
  brew-llvm)
    brew install llvm
    prefix=$(brew --prefix llvm)
    compilers "$prefix/bin/clang" "$prefix/bin/clang++"
    other clang clang++
    ;;
  brew-gcc)
    brew install gcc
    major=$(brew list --versions gcc | awk '{print $2}' | cut -d. -f1)
    compilers "gcc-$major" "g++-$major"
    other clang clang++
    ;;
  # Windows runners (Git Bash).
  msvc)
    # CC and CXX stay unset: mud finds Visual Studio itself. The second compiler is Visual
    # Studio's own clang-cl, or else LLVM's.
    clang_cl="$(visual_studio)/VC/Tools/Llvm/x64/bin/clang-cl.exe"
    if [[ ! -f $clang_cl ]]; then
      newest_llvm
      clang_cl="C:/Program Files/LLVM/bin/clang-cl.exe"
    fi
    other "$clang_cl" "$clang_cl"
    ;;
  msvc-older-toolset)
    vs=$(visual_studio)
    default=$(tr -d '\r\n ' < "$vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt")
    older=$(ls "$vs/VC/Tools/MSVC" | grep -v "^$default\$" | sort -V | head -1 || true)
    [[ -n $older ]] || skip "only the default MSVC toolset ($default) on this runner"
    cl="$vs/VC/Tools/MSVC/$older/bin/Hostx64/x64/cl.exe"
    [[ -f $cl ]] || skip "MSVC $older has no x64 compiler on this runner"
    compilers "$cl" "$cl"
    other "$(default_cl)" "$(default_cl)"
    ;;
  clang-cl)
    newest_llvm
    clang_cl="C:/Program Files/LLVM/bin/clang-cl.exe"
    compilers "$clang_cl" "$clang_cl"
    other "$(default_cl)" "$(default_cl)"
    ;;
  vs-clang-cl)
    clang_cl="$(visual_studio)/VC/Tools/Llvm/x64/bin/clang-cl.exe"
    [[ -f $clang_cl ]] || skip "Visual Studio's Clang component is not installed on this runner"
    compilers "$clang_cl" "$clang_cl"
    other "$(default_cl)" "$(default_cl)"
    ;;
  clang-gnu)
    newest_llvm
    bin="C:/Program Files/LLVM/bin"
    compilers "$bin/clang.exe" "$bin/clang++.exe"
    other "$(default_cl)" "$(default_cl)"
    ;;
  mingw)
    # <folder>: a MinGW-w64 install whose bin holds gcc.exe. Its bin goes on PATH so that the
    # programs mud runs find libstdc++'s DLLs.
    folder=$(cygpath -m "$1")
    [[ -f $folder/bin/g++.exe ]] || skip "no MinGW-w64 in $folder on this runner"
    compilers "$folder/bin/gcc.exe" "$folder/bin/g++.exe"
    cygpath -w "$folder/bin" >> "$GITHUB_PATH"
    other "$(default_cl)" "$(default_cl)"
    ;;
  *)
    echo "unknown compiler kind: $kind" >&2
    exit 2
    ;;
esac
