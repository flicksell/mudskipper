"""Makes this checkout's mud write every text it hashes to $MUD_KEY_DUMP/<sha256>: keys, profiles,
compiler macros. For measuring only; run before mud is built."""
import pathlib
import sys

path = pathlib.Path(sys.argv[1]) / "src/util/hash.cpp"
text = path.read_text(encoding="utf-8")
old = "  hasher.update(bytes.data(), bytes.size());\n  return hasher.finish();\n"
new = """  hasher.update(bytes.data(), bytes.size());
  std::string hex = hasher.finish();
  if (const char* folder = std::getenv("MUD_KEY_DUMP"); folder != nullptr && bytes.size() < 4000000) {
    std::ofstream(std::filesystem::path(folder) / hex, std::ios::binary) << bytes;
  }
  return hex;
"""
assert text.count(old) == 1
text = text.replace(old, new).replace("#include <cstring>\n", "#include <cstdlib>\n#include <cstring>\n")
if "#include <filesystem>" not in text:
    text = text.replace("#include <fstream>\n", "#include <filesystem>\n#include <fstream>\n")
# MSVC warns of getenv, and mud is built with warnings as errors.
path.write_text("#define _CRT_SECURE_NO_WARNINGS\n" + text, encoding="utf-8")
