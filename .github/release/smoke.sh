#!/bin/sh
# Release smoke test on Linux and macOS: installs mud with install.sh from the archives in the
# folder $1, then makes a first project with it. Run by .github/workflows/release.yml on a clean
# machine or container that has a C++ compiler, curl, tar and git, and no CMake or Ninja on PATH.
# With musl for its C library it has to have both, since those that mud downloads need glibc.
set -eu

repo=$(cd "$(dirname "$0")/../.." && pwd)
dist=$(cd "$1" && pwd)
# Left behind for the runner to throw away: the store makes some of its files read-only.
work=$(mktemp -d)
# A home of its own: an empty ~/.mud, so mud fetches its own CMake and Ninja, and no ~/.local/bin.
export HOME="$work/home"
mkdir -p "$HOME"
# Settings that a new user has not made.
unset MUD_CMAKE MUD_NINJA MUD_HOME
installed="$HOME/.local/bin/mud"
step() { printf '\n=== %s\n' "$1"; }
fail() { printf 'smoke: FAILED: %s\n' "$1" >&2; exit 1; }
has() { case $1 in *"$2"*) ;; *) fail "\`$2\` is not in: $1" ;; esac; }
# prints <text> <command>...: the command's standard output holds the text.
prints() {
  text=$1
  shift
  out=$("$@") || fail "$* exited with $?"
  echo "$out"
  has "$out" "$text"
}
# A second build in this folder finds everything done.
builds_nothing() {
  said=$(mud build 2>&1) || fail "the second build: $said"
  echo "$said"
  case $said in *Building* | *Configuring* | *Fetching*) fail "the second build did something" ;; esac
  has "$said" "Finished dev in"
}

step "a truncated install.sh runs nothing"
size=$(wc -c <"$repo/install.sh")
for length in 100 400 1000 2000 $((size / 2)) $((size - 10)) $((size - 3)); do
  head -c "$length" "$repo/install.sh" | MUD_DOWNLOAD_URL="file://$dist" sh >/dev/null 2>&1 || true
  [ ! -e "$installed" ] || fail "install.sh cut at $length bytes installed mud"
done

step "a wrong checksum installs nothing"
mkdir "$work/bad"
cp "$dist"/* "$work/bad/"
for archive in "$work"/bad/*.tar.gz; do printf 'x' >>"$archive"; done
if MUD_DOWNLOAD_URL="file://$work/bad" sh "$repo/install.sh"; then fail "install.sh accepted a bad checksum"; fi
[ ! -e "$installed" ] || fail "install.sh installed mud despite a bad checksum"

step "install.sh piped from curl"
curl -fsSL "file://$repo/install.sh" | MUD_DOWNLOAD_URL="file://$dist" sh
[ -x "$installed" ] || fail "install.sh did not install $installed"

step "install.sh again: it takes the place of what is there, and says how to uninstall"
said=$(MUD_DOWNLOAD_URL="file://$dist" sh "$repo/install.sh")
echo "$said"
has "$said" "to $installed, in place of mud "
has "$said" "rm -rf \"$HOME/.mud\" \"$installed\""
[ "$(ls -A "$HOME/.local/bin")" = mud ] || fail "install.sh left files beside mud"

step "install.sh into a given folder"
MUD_DOWNLOAD_URL="file://$dist" MUD_INSTALL_DIR="$work/elsewhere" sh "$repo/install.sh"
"$work/elsewhere/mud" --version

step "the licences in the archive"
mkdir "$work/archive"
case $(uname -s) in
  Darwin) target=universal-apple-darwin ;;
  *) target=$(uname -m)-unknown-linux-musl ;;
esac
tar -xzf "$dist/mud-$target.tar.gz" -C "$work/archive"
sh "$repo/.github/release/licences.sh" "$work/licences" "$target"
cmp "$repo/LICENSE" "$work/archive/LICENSE"
cmp "$work/licences" "$work/archive/THIRD-PARTY-LICENSES"

# Only the system's folders and the installed mud: no CMake or Ninja from the machine, but with musl.
export PATH="$HOME/.local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
musl=$(ls /lib/ld-musl-* 2>/dev/null || true)
if [ -z "$musl" ]; then
  if command -v cmake || command -v ninja; then fail "cmake or ninja is on PATH"; fi
fi

step "mud --version"
version=$(sed -n 's/^project(mudskipper VERSION \([^ ]*\) .*/\1/p' "$repo/CMakeLists.txt")
said=$(mud --version)
echo "$said"
has "$said" "mud $version ($(printf %.12s "${GITHUB_SHA:-}")"
case $said in *" $(uname -m | sed 's/arm64/aarch64/')-"*")") ;; *) fail "it names another machine" ;; esac

cd "$work"
step "mud new hello"
mud new hello
cd hello
step "mud build"
mud build
step "mud run"
prints "Hello from hello!" mud run

step "whose CMake and Ninja that took"
downloaded=$(ls "$HOME/.mud/tools" 2>/dev/null || true)
echo "downloaded: ${downloaded:-nothing}"
for tool in cmake ninja; do
  case $downloaded in
    *"$tool-"*) [ -z "$musl" ] || fail "mud downloaded a $tool that needs glibc" ;;
    *) [ -n "$musl" ] || fail "mud did not download its own $tool" ;;
  esac
done

step "an existing CMake project, unchanged"
cp -R "$repo/.github/release/packer" "$work/packer"
cd "$work/packer"
prints "packer with" mud run # or "without": the machine may have no zlib
builds_nothing
[ "$(ls -A | tr '\n' ' ')" = ".mud CMakeLists.txt main.cpp " ] || fail "mud build left files in the project"
machine=$(mud -q run)

step "one library moved with mud add zlib"
mud add zlib
prints "packer with zlib" mud run
has "$(mud status)" "mud store"
builds_nothing
step "and moved back"
mud remove zlib
prints "$machine" mud run
builds_nothing

cd "$work/hello"
step "mud add fmt"
mud add fmt
cat >src/main.cpp <<'EOF'
#include <fmt/core.h>

int main() { fmt::print("Hello from fmt {}!\n", FMT_VERSION); }
EOF
step "mud run with fmt"
prints "Hello from fmt " mud run
builds_nothing

step "two libraries in one mud add"
cd "$work"
mud new two
cd two
mud add fmt nlohmann-json
cat >src/main.cpp <<'EOF'
#include <fmt/core.h>
#include <nlohmann/json.hpp>

int main() { fmt::print("{}\n", nlohmann::json{{"libraries", 2}}.dump()); }
EOF
prints '{"libraries":2}' mud run
builds_nothing

step "a version that is not the newest"
cd "$work"
mud new older
cd older
mud add fmt@11.2.0
cp ../hello/src/main.cpp src/main.cpp
prints "Hello from fmt 110200!" mud run
builds_nothing

# The newest release, which this one is to follow, needs to be told of Alpine's CMake and Ninja.
if [ -z "$musl" ]; then
  step "a project and the libraries of the newest release"
  newest=$(cat "$repo/.github/release/newest.txt")
  MUD_DOWNLOAD_URL="https://github.com/flicksell/mudskipper/releases/download/$newest" MUD_INSTALL_DIR="$work/before" sh "$repo/install.sh"
  mkdir "$work/used"
  cp -R "$HOME/.mud/tools" "$work/used/tools"
  export MUD_HOME="$work/used"
  cd "$work"
  "$work/before/mud" new upgraded
  cd upgraded
  "$work/before/mud" add fmt
  cp ../hello/src/main.cpp src/main.cpp
  "$work/before/mud" build
  cp mud.lock ../before.lock
  said=$(mud build 2>&1) || fail "the first build after the upgrade: $said"
  echo "$said"
  case $said in
    *"each is built once more"*) ;;
    *"Building fmt"*) fail "the library is built again, and nothing says why" ;;
  esac
  cmp mud.lock ../before.lock || fail "the upgrade changed mud.lock"
  prints "Hello from fmt " mud run
  builds_nothing
  unset MUD_HOME
fi

step "mud doctor"
mud doctor
step "passed"
