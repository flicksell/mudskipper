"""Builds the ten libraries of project/ with mud and keeps, in --out/<label>/: the entries (store/),
every text mud hashed (keys/), what the machine is (facts.json) and what mud printed."""
import argparse
import hashlib
import json
import os
import pathlib
import platform
import re
import shutil
import subprocess
import sys
import time

HERE = pathlib.Path(__file__).resolve().parent


def said(*command, env=None):
    try:
        run = subprocess.run(command, capture_output=True, text=True, errors="replace", timeout=120, env=env)
        return (run.stdout + run.stderr).strip()
    except (OSError, subprocess.TimeoutExpired) as error:
        return f"! {error}"


def digest(path):
    try:
        with open(path, "rb") as file:
            return hashlib.file_digest(file, "sha256").hexdigest() if hasattr(hashlib, "file_digest") \
                else hashlib.sha256(file.read()).hexdigest()
    except OSError as error:
        return f"! {error}"


def facts():
    out = {"platform": platform.platform(), "machine": platform.machine(),
           "image": os.environ.get("ImageOS", "") + " " + os.environ.get("ImageVersion", ""),
           "cpu": ""}
    if sys.platform.startswith("linux"):
        out["os"] = re.findall(r'PRETTY_NAME="?([^"\n]*)', pathlib.Path("/etc/os-release").read_text())[0]
        out["cpu"] = (re.findall(r"model name\s*: (.*)", pathlib.Path("/proc/cpuinfo").read_text()) or [""])[0]
        out["libc"] = said("ldd", "--version").splitlines()[:1]
        out["packages"] = said("sh", "-c", "dpkg-query -W 'g++*' 'gcc-*' 'libc6*' 'libstdc++*' binutils perl python3 make 2>/dev/null"
                               " || rpm -q gcc-c++ glibc glibc-devel libstdc++ libstdc++-devel binutils perl python3 make 2>/dev/null"
                               " || apk list -I 2>/dev/null | grep -E '^(g..|gcc|musl|libstdc|binutils|perl|python3|make)-'").splitlines()
    cxx = os.environ.get("CXX", "c++")
    if sys.platform != "win32":
        found = shutil.which(cxx) or cxx
        out["cxx"] = {"path": os.path.realpath(found), "sha256": digest(os.path.realpath(found)), "says": said(cxx, "-v")}
        for part in ("cc1", "cc1plus", "as", "ld", "libstdc++.a", "libc.a", "libm.so.6"):
            option = "-print-file-name=" if "." in part else "-print-prog-name="
            path = said(cxx, option + part)
            path = shutil.which(path) or path
            out[part] = {"path": os.path.realpath(path), "sha256": digest(os.path.realpath(path))}
    if sys.platform == "darwin":
        out["xcode"] = [said("xcodebuild", "-version"), said("xcrun", "--show-sdk-path"), said("sw_vers")]
    for tool in ("python3", "python", "perl", "make", "cmake", "ninja"):
        path = shutil.which(tool)
        if path:
            out[tool] = {"path": path, "real": os.path.realpath(path), "sha256": digest(os.path.realpath(path))}
    return out


def main():
    args = argparse.ArgumentParser()
    args.add_argument("--mud", required=True)
    args.add_argument("--label", required=True)
    args.add_argument("--out", required=True)
    args.add_argument("--home", default="C:\\mh" if sys.platform == "win32" else "/tmp/mh")
    args.add_argument("--cpp", default="20")
    args.add_argument("--release", action="store_true")
    args = args.parse_args()
    home, out = pathlib.Path(args.home), pathlib.Path(args.out) / args.label
    keys = out / "keys"
    keys.mkdir(parents=True)
    project = pathlib.Path(args.home + "-project")
    shutil.rmtree(project, ignore_errors=True)
    shutil.copytree(HERE / "project", project)
    manifest = project / "mud.toml"
    manifest.write_text(manifest.read_text().replace("cpp = 20", f"cpp = {args.cpp}"))
    home.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "MUD_HOME": str(home), "MUD_KEY_DUMP": str(keys.resolve())}
    print(args.label, json.dumps(facts())[:600], flush=True)
    start = time.monotonic()
    command = [str(pathlib.Path(args.mud).resolve()), "build", *(["--release"] if args.release else [])]
    with open(out / "mud.txt", "wb") as log:
        code = subprocess.run(command, cwd=project, env=env, stdout=log, stderr=subprocess.STDOUT).returncode
    seconds = round(time.monotonic() - start, 1)
    print((out / "mud.txt").read_text(errors="replace")[-3500:])
    (out / "facts.json").write_text(json.dumps(
        {**facts(), "label": args.label, "home": str(home), "cpp": args.cpp, "exit": code, "seconds": seconds}, indent=1))
    if (home / "store").is_dir():
        shutil.move(str(home / "store"), str(out / "store"))
    shutil.rmtree(home / "resolved", ignore_errors=True)
    for log in (home / "build").glob("*.log"):
        shutil.copy(log, out)
    print(args.label, "exit", code, "in", seconds, "s", flush=True)
    return 0  # what did not build is a result too


sys.exit(main())
