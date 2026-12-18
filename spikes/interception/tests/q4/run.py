#!/usr/bin/env python3
"""Runs tests/q4 with the mud hook against a store built by mudspike.py.
usage: MUD_SPIKE_WORK=<work dir> python3 run.py"""
import json, os, sys, shutil, collections
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import mudspike as m
names = ["fmt", "spdlog", "nlohmann_json", "googletest", "catch2", "glfw", "glm", "yaml-cpp", "pugixml", "cxxopts",
         "tinyxml2", "abseil", "re2", "zlib", "libpng", "sdl3", "freetype", "curl", "benchmark", "raylib", "box2d",
         "zstd", "protobuf", "gflags", "glog", "cpr", "ada", "expat", "libjpeg-turbo", "libsndfile", "libogg"]
deps = {}
for n in names:
    spec = m.LIBS[n]
    root = {n} | set(spec.get("root", []))
    memo = m.RESOLVED / f"{n}-{m.sha16(m.canon([m.source_id(spec), spec.get('options', {}), sorted(root)]))}.json"
    deps[n] = json.loads(memo.read_text())["key"]
visible = m.closure(deps)
m.write_toolchain()
b = m.BUILD / "q4"
shutil.rmtree(b, ignore_errors=True)
state = Path(str(b) + ".state")
m.write_state(state, visible, set(names))
cmd = m.configure_cmd(Path(__file__).resolve().parent, b, state, visible, None, {}, False)
rc, out, secs = m.sh(cmd, m.LOGS / "q4.log", m.cmake_env(visible))
reqs = [r for r in m.read_requests(state) if r["method"] == "fetchcontent"]
print(f"configure rc={rc} in {secs:.1f}s; {len(reqs)} FetchContent requests")
how = collections.Counter(r["answer"] for r in reqs)
print("answered:", dict(how))
for r in reqs:
    if r["answer"] != "store-by-url":
        print("  not by url:", r["name"], r["answer"], r["url"])
if rc:
    i = out.find("CMake Error"); print(out[i:i + 600])
rows = [l.split("\t") for l in (b / "q4.tsv").read_text().splitlines()] if (b / "q4.tsv").exists() else []
tally = collections.Counter()
for name, target, res in rows:
    if target.startswith("<"):
        ok = bool(res) and os.path.isdir(res)
        tally["source_dir ok" if ok else "source_dir missing"] += 1
        continue
    kind = "imported" if res == "imported" else ("alias" if res.startswith("alias") else "MISSING")
    tally[kind] += 1
    print(f"  {name:14} {target:28} {res}")
print(dict(tally))
