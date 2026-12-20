"""Writes a C file that says which interpreter ran this script."""

import json
import sys

with open(sys.argv[1], "w", encoding="utf-8") as out:
    out.write("int generated_major(void) { return %d; }\n" % sys.version_info[0])
    out.write("const char *generated_by(void) { return %s; }\n" % json.dumps(sys.executable))
