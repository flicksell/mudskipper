#!/bin/bash
# Runs the real CMake; a configure that includes the hook leaves the numbers of the hook's lines it
# ran, by what is configured: library, pure (the project mud generates) or bridge (a project's own CMake).
real="$(dirname "$(readlink -f "$0")")/cmake-real"
hook=""; src=""; bin=""; prev=""
for a in "$@"; do
  case "$a" in
    --build|--install|-E|-P|--version) exec "$real" "$@" ;;
    -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES*mud-hook*) hook="${a##*/}" ;;
  esac
  [ "$prev" = -S ] && src="$a"; [ "$prev" = -B ] && bin="$a"; prev="$a"
done
[ -n "$hook" ] || exec "$real" "$@"
kind=bridge
case "$src" in */.mud/*) kind=pure ;; esac
case "$bin" in */.mud/*) ;; *) kind=library ;; esac
t=$(mktemp /tmp/trace/$kind-XXXXXXXX)
echo "$kind $src $bin" > "$t.what"
"$real" --trace-format=json-v1 --trace-redirect="$t" --trace-source="$hook" "$@"
s=$?
grep -oE '"line":[0-9]+' "$t" | cut -d: -f2 | sort -un > "$t.lines"
rm -f "$t"
exit $s
