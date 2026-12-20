"""The configure of `configure` for Windows, run by Python as OpenSSL's is by Perl: writes an
NMake makefile and the .pc file into the current folder for the sources next to this script."""

import os
import sys

prefix = None
dep = None
for arg in sys.argv[1:]:
    if arg.startswith("--prefix="):
        prefix = arg[len("--prefix=") :]
    elif arg.startswith("--with-dep="):
        dep = arg[len("--with-dep=") :]
    else:
        sys.exit(f"configure: unknown argument {arg}")
if not prefix:
    sys.exit("configure: --prefix is required")
if dep and not os.path.isfile(os.path.join(dep, ".mud-meta.json")):
    print(f"configure: {dep} is not a built dependency", file=sys.stderr)
    sys.exit(3)
srcdir = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(srcdir, "NMakefile.in"), encoding="utf-8") as template:
    text = template.read()
with open("Makefile", "w", encoding="utf-8") as makefile:
    makefile.write(text.replace("@PREFIX@", prefix).replace("@SRCDIR@", srcdir))
with open(os.path.join(srcdir, "becommands.pc.in"), encoding="utf-8") as template:
    text = template.read()
with open("becommands.pc", "w", encoding="utf-8") as pc:
    pc.write(text.replace("@PREFIX@", prefix.replace("\\", "/")))
print(f"configured for {prefix}")
