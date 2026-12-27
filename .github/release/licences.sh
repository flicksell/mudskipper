#!/bin/sh
# Writes the licences of other projects' code that is in the mud binary into the file $1, each
# under the project's name: every folder of third_party/ but those that are not in it. $2 is the
# target the binary is for: only the Linux ones hold musl, the C library they are linked with.
set -eu

root=$(cd "$(dirname "$0")/../.." && pwd)
{
  echo "mud holds code of the projects below. Its own licence is in LICENSE."
  for folder in "$root"/third_party/*/; do
    name=$(basename "$folder")
    case $name in
      doctest) continue ;; # the unit tests only
      musl) case $2 in *-linux-musl) ;; *) continue ;; esac ;;
    esac
    [ -s "$folder/LICENSE" ] || { echo "third_party/$name has no LICENSE" >&2; exit 1; }
    printf '\n================================ %s\n\n' "$name"
    cat "$folder/LICENSE"
  done
} >"$1"
