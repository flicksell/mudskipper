#!/bin/bash
# Runs the real CMake; a configure that includes the hook also leaves the numbers of the hook's lines it ran.
real="$(dirname "$(readlink -f "$0")")/cmake-real"
hook=""
for a in "$@"; do
  case "$a" in
    --build|--install|-E|-P|--version) exec "$real" "$@" ;;
    -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES*mud-hook*) hook="${a##*/}" ;;
  esac
done
[ -n "$hook" ] || exec "$real" "$@"
t=$(mktemp /tmp/trace/XXXXXXXX)
"$real" --trace-format=json-v1 --trace-redirect="$t" --trace-source="$hook" "$@"
s=$?
grep -oE '"line":[0-9]+' "$t" | cut -d: -f2 | sort -un > "$t.lines"
rm -f "$t"
exit $s
