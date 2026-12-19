#!/bin/sh
# Release smoke test on Linux and macOS: installs mud with install.sh from the archives in the
# folder $1, then makes a first project with it. Run by .github/workflows/release.yml on a clean
# machine or container that has a C++ compiler, curl, tar and git, and no CMake or Ninja on PATH
# (unless MUD_CMAKE and MUD_NINJA name them).
set -eu

repo=$(cd "$(dirname "$0")/../.." && pwd)
dist=$(cd "$1" && pwd)
# Left behind for the runner to throw away: the store makes some of its files read-only.
work=$(mktemp -d)
# A home of its own: an empty ~/.mud, so mud fetches its own CMake and Ninja, and no ~/.local/bin.
export HOME="$work/home"
mkdir -p "$HOME"
installed="$HOME/.local/bin/mud"
step() { printf '\n=== %s\n' "$1"; }
fail() { printf 'smoke: FAILED: %s\n' "$1" >&2; exit 1; }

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

step "install.sh into a given folder"
MUD_DOWNLOAD_URL="file://$dist" MUD_INSTALL_DIR="$work/elsewhere" sh "$repo/install.sh"
"$work/elsewhere/mud" --version

# Only the system's folders and the installed mud: no CMake or Ninja from the machine.
export PATH="$HOME/.local/bin:/usr/bin:/bin:/usr/sbin:/sbin"
if [ -z "${MUD_CMAKE:-}" ]; then
  if command -v cmake || command -v ninja; then fail "cmake or ninja is on PATH"; fi
fi

step "mud --version"
mud --version

cd "$work"
step "mud new hello"
mud new hello
cd hello
step "mud build"
mud build
step "mud run"
out=$(mud run)
echo "$out"
case $out in *"Hello from hello!"*) ;; *) fail "mud run printed: $out" ;; esac

# On a musl distribution mud's leak check takes the C library's own headers in /usr/include
# (stdbool.h) for a library from the machine, so dependencies do not build there yet.
if [ -n "${MUD_SMOKE_NO_DEPENDENCIES:-}" ]; then
  step "passed (without dependencies)"
  exit 0
fi

step "mud add fmt"
mud add fmt
cat >src/main.cpp <<'EOF'
#include <fmt/core.h>

int main() { fmt::print("Hello from fmt {}!\n", FMT_VERSION); }
EOF
step "mud run with fmt"
out=$(mud run)
echo "$out"
case $out in *"Hello from fmt "*) ;; *) fail "mud run printed: $out" ;; esac
step "passed"
