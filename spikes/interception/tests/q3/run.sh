#!/bin/sh
# usage: run.sh <work dir with a store built by mudspike.py>
# Answers the five lookups from the store in several ways, with and without the
# search restrictions, and prints where each one actually came from.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
W=$1
meta() { python3 - "$W" "$1" <<'PY'
import json, sys, glob, os
w, name = sys.argv[1], sys.argv[2]
# newest entry of that package
c = sorted(glob.glob(f"{w}/store/{name}-*/.mud-meta.json"), key=os.path.getmtime)
print(os.path.dirname(c[-1]))
PY
}
Z=$(meta zlib); P=$(meta libpng); J=$(meta libjpeg-turbo); F=$(meta freetype); C=$(meta curl)
cfg() { d=$(find "$1" -iname "$2" | head -1); [ -n "$d" ] && dirname "$d"; }
DEFS="-DQ3_ZLIB_PREFIX=$Z -DQ3_ZLIB_DIR=$(cfg $Z ZLIBConfig.cmake)
-DQ3_PNG_PREFIX=$P -DQ3_PNG_DIR=$(cfg $P PNGConfig.cmake)
-DQ3_JPEG_PREFIX=$J -DQ3_JPEG_DIR=
-DQ3_Freetype_PREFIX=$F -DQ3_Freetype_DIR=$(cfg $F freetype-config.cmake)
-DQ3_freetype_PREFIX=$F -DQ3_freetype_DIR=$(cfg $F freetype-config.cmake)
-DQ3_CURL_PREFIX=$C -DQ3_CURL_DIR=$(cfg $C CURLConfig.cmake)"
for restr in restricted unrestricted; do
  for how in dir root dir+root config-only prefer-config; do
    echo "=== $how / $restr"
    B="$W/q3/$restr-$how"; rm -rf "$B"
    if [ $restr = restricted ]; then
      TC="-DCMAKE_TOOLCHAIN_FILE=$W/toolchain.cmake -DCMAKE_PREFIX_PATH=$Z;$P;$J;$F;$C"
    else
      TC=""
    fi
    cmake -S "$HERE" -B "$B" -G Ninja -DCMAKE_MAKE_PROGRAM="$(command -v ninja)" $TC \
      -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES="$HERE/provider.cmake" -DQ3_HOW=$how $DEFS 2>&1 \
      | grep -E "RESULT|CMake Error|could not find" | sed -e "s#$W/store#<store>#g" -e 's/^-- RESULT //' -e 's#/Library/Developer/CommandLineTools/SDKs/MacOSX.sdk#<SDK>#g'
  done
done
