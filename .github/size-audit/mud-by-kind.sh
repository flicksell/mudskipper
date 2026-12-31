#!/bin/bash
# Runs mud, and has its coverage kept by the kind of project it is started in:
# bridge (a CMake project of its own), pure (mud.toml alone), none (no project).
d="$PWD"; kind=none
while [ "$d" != / ]; do
  if [ -f "$d/CMakeLists.txt" ]; then kind=bridge; break; fi
  if [ -f "$d/mud.toml" ]; then
    kind=pure
    if grep -q '^\[workspace\]' "$d/mud.toml"; then
      for m in $(find "$d" -mindepth 2 -maxdepth 4 -name CMakeLists.txt -not -path '*/.mud/*' 2>/dev/null); do
        [ -f "$(dirname "$m")/mud.toml" ] && kind=bridge
      done
    fi
    break
  fi
  d="$(dirname "$d")"
done
echo "${SA_TEST:-?} $kind ${1:-}" >> /tmp/cov/tests.log
export LLVM_PROFILE_FILE="/tmp/cov/$kind-%8m.profraw"
exec @MUD@ "$@"
