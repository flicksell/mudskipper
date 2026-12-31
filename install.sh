#!/bin/sh
# Installs mud on Linux or macOS from a GitHub release. Needs curl and tar; never needs root.
#
#   curl -fsSL https://raw.githubusercontent.com/flicksell/mudskipper/main/install.sh | sh
#
# MUD_INSTALL_DIR   the folder to install into (default: ~/.local/bin)
# MUD_DOWNLOAD_URL  the folder that holds the archives (default: the newest release); for one
#                   release: https://github.com/flicksell/mudskipper/releases/download/<tag>
#
# Everything happens in main, called on the last line: a download cut short runs nothing.

set -eu

say() { printf 'mud-install: %s\n' "$1"; }
fail() { printf 'mud-install: error: %s\n' "$1" >&2; exit 1; }
need() { command -v "$1" >/dev/null 2>&1 || fail "$1 is required"; }

sha256_of() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d' ' -f1
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | cut -d' ' -f1
  elif command -v openssl >/dev/null 2>&1; then
    openssl dgst -sha256 -r "$1" | cut -d' ' -f1
  else
    fail "sha256sum, shasum or openssl is required to verify the download"
  fi
}

main() {
  dir=${MUD_INSTALL_DIR:-$HOME/.local/bin}

  # One static binary for each Linux architecture; one universal binary for macOS.
  case $(uname -s) in
    Linux) system=unknown-linux-musl ;;
    Darwin) system=apple-darwin ;;
    *) fail "this script installs mud on Linux and macOS; on Windows use install.ps1" ;;
  esac
  case $(uname -m) in
    x86_64 | amd64) arch=x86_64 ;;
    aarch64 | arm64) arch=aarch64 ;;
    *) fail "there is no mud build for $(uname -m)" ;;
  esac
  [ "$system" = apple-darwin ] && arch=universal
  archive=mud-$arch-$system.tar.gz

  need curl
  need tar
  tmp=$(mktemp -d 2>/dev/null || mktemp -d -t mud-install)
  trap 'rm -rf "$tmp"' EXIT
  trap 'exit 1' HUP INT TERM

  base=${MUD_DOWNLOAD_URL:-}
  if [ -z "$base" ]; then
    # Not GitHub's own releases/latest, which leaves pre-releases out.
    newest=https://raw.githubusercontent.com/flicksell/mudskipper/main/.github/release/newest.txt
    tag=$(curl -fsSL --proto-redir =https --retry 3 "$newest") || fail "cannot download $newest, which names the newest release"
    case $tag in
      v[0-9]*) base=https://github.com/flicksell/mudskipper/releases/download/$tag ;;
      *) fail "$newest names no release" ;;
    esac
  fi

  say "downloading $base/$archive"
  curl -fsSL --proto-redir =https --retry 3 -o "$tmp/$archive" "$base/$archive" || fail "cannot download $base/$archive"
  curl -fsSL --proto-redir =https --retry 3 -o "$tmp/$archive.sha256" "$base/$archive.sha256" ||
    fail "cannot download $base/$archive.sha256"
  expected=$(cut -d' ' -f1 <"$tmp/$archive.sha256")
  actual=$(sha256_of "$tmp/$archive")
  [ -n "$expected" ] && [ "$expected" = "$actual" ] ||
    fail "the checksum of $archive does not match (expected $expected, got $actual)"

  mkdir "$tmp/unpacked"
  tar -xzf "$tmp/$archive" -C "$tmp/unpacked"
  [ -f "$tmp/unpacked/mud" ] || fail "$archive holds no mud"
  mkdir -p "$dir"
  # Copied next to the target, then renamed over it: a mud that is running keeps working, and one
  # that does not run here never takes the place of one that does.
  new=$dir/.mud-install.$$
  trap 'rm -rf "$tmp" "$new"' EXIT
  cp -p "$tmp/unpacked/mud" "$new" # with its date, which `mud doctor` reads
  chmod 755 "$new"
  version=$("$new" --version) || fail "the mud in $archive does not run on this machine"
  before=
  if [ -x "$dir/mud" ]; then before=$("$dir/mud" --version 2>/dev/null) || before="another mud"; fi
  mv -f "$new" "$dir/mud"
  say "installed $version to $dir/mud${before:+, in place of $before}"

  case ":$PATH:" in
    *":$dir:"*) ;;
    *)
      case ${SHELL:-} in
        */zsh) profile='~/.zshrc' ;;
        */bash) [ "$system" = apple-darwin ] && profile='~/.bash_profile' || profile='~/.bashrc' ;;
        *) profile='your shell profile' ;;
      esac
      say "$dir is not on your PATH. Add this line to $profile, then open a new terminal:"
      printf '\n    export PATH="%s:$PATH"\n\n' "$dir"
      ;;
  esac

  # Where mud keeps libraries and tools; the sources there are read-only.
  say "to uninstall mud and all it has built:"
  printf '\n    chmod -R u+w "%s" 2>/dev/null; rm -rf "%s" "%s"\n\n' "${MUD_HOME:-$HOME/.mud}" "${MUD_HOME:-$HOME/.mud}" "$dir/mud"
}

main "$@"
