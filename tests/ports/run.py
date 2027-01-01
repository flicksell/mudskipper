"""Ports real projects from their CMake files to mud.toml, for docs/notes/no-cmake-2.md. For each:
its own CMake files built by mud, `mud init --pure` and how far that draft gets, then the files of
tests/ports/<project> in its place: `mud compare` in both profiles, and the tests once every CMake
file of the project is gone. Writes out/."""
import json, os, pathlib, platform, re, shutil, subprocess, sys, time

HERE = pathlib.Path(__file__).resolve().parent
WORK = pathlib.Path(os.environ["WORK"]).resolve()
OUT = pathlib.Path("out").resolve()
WIN = os.name == "nt"
MUD = os.environ.get("MUD") or str(pathlib.Path("build/mud.exe" if WIN else "build/mud").resolve())
UNIX, MAC, LINUX = ("Linux", "Darwin"), ("Darwin",), ("Linux",)
ALL = (*UNIX, "Windows")
P = {
    "cJSON": ("DaveGamble/cJSON", "6d9f2443ab071f86e5d9b43025a40929ec41c46c", ALL),
    "FTXUI": ("ArthurSonzogni/FTXUI", "df42a68fbc2156e7463ceb74478dd6805e21ca12", ALL),
    "btop": ("aristocratos/btop", "90b0b43b2b830402937735be7bb6465abafa3a1a", UNIX),
    "cmark": ("commonmark/cmark", "c9de3637419413349f4e8b71cc247cd52e3d7317", ALL),
    "cppcheck": ("danmar/cppcheck", "b6c3165e4763feaedd3df09a9b45c764d341dba6", ALL),
    "julius": ("bvschaik/julius", "9e8d38a0bc25ed4c14ae82782fa11b430a104052", ALL),
    "timg": ("hzeller/timg", "a40148448f2bb95c97cf8515bff4d857a8e481b6", LINUX),
    "fastfetch": ("fastfetch-cli/fastfetch", "765cc1d7c1c50339947f55e80493536cc04de196", UNIX),
}
# btop's template has three names of its own; two become CMake's, as a person would write them.
EDITS = {"btop": ("src/config.h.in", [("@COMPILER@", "@CMAKE_CXX_COMPILER_ID@"), ("@COMPILER_VERSION@", "@CMAKE_CXX_COMPILER_VERSION@")])}


def run(name, folder, label, *args, limit=2400):
    start = time.time()
    try:
        done = subprocess.run([MUD, *args], cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=limit)
        code, text = done.returncode, done.stdout.decode("utf-8", "replace")
    except subprocess.TimeoutExpired as e:
        code, text = -9, (e.stdout or b"").decode("utf-8", "replace")
    (OUT / f"{name}.{label}.log").write_text(text, encoding="utf-8")
    print(f"$ mud {' '.join(args)}   # {label}: exit {code}, {time.time() - start:.0f} s", flush=True)
    return code, text


def tests(text):
    seen = {}
    for name, result in re.findall(r"Test +#\d+: (\S+) \.*\s*(Passed|\*\*\*[A-Za-z ()]+|Subprocess[a-z ]*)", text):
        seen[name] = result.strip("* ")
    return seen


def told(t):
    return f"{sum(v == 'Passed' for v in t.values())} of {len(t)}" + "".join(f"; {k}: {v}" for k, v in t.items() if v != "Passed")


def tail(text, n=45):
    lines = [x for x in text.splitlines() if re.search(r"error|help:|FAILED|undefined|unresolved|duplicate|warning: [a-z]+\.", x)]
    print("\n".join("    " + x[:400] for x in (lines or text.splitlines())[-n:]), flush=True)


def code_lines(path):
    return sum(1 for line in open(path, encoding="utf8") if line.strip() and not line.strip().startswith("#")) if path.exists() else 0


def project(name):
    url, rev, _ = P[name]
    port, folder, bare = HERE / name, WORK / name, WORK / (name + "-bare")
    folder.mkdir(parents=True)
    for c in (["init", "-q"], ["remote", "add", "origin", "https://github.com/" + url], ["fetch", "-q", "--depth", "1", "origin", rev], ["checkout", "-q", "FETCH_HEAD"]):
        for left in (3, 2, 1, 0):  # the network of a runner is not always there
            if subprocess.run(["git", *c], cwd=folder).returncode == 0:
                break
            assert left, c
            time.sleep(20)
    for key, tool in (("CC", "gcc-14"), ("CXX", "g++-14")):  # btop needs std::ranges::to
        os.environ.pop(key, None)
        if name == "btop" and platform.system() == "Linux":
            os.environ[key] = tool
    shutil.copytree(folder, bare, symlinks=True)
    r = {"project": name, "system": platform.system()}
    if (port / "wrapped.toml").exists():
        shutil.copy(port / "wrapped.toml", folder / "mud.toml")
    start = time.time()
    code, text = run(name, folder, "cmake-build", "build", "--release")
    r["CMake files: build"], r["seconds, with libraries"] = code, round(time.time() - start)
    if code: tail(text)
    code, text = run(name, folder, "cmake-test", "test", "--release")
    r["CMake files: tests"] = told(tests(text))

    code, text = run(name, folder, "init", "init", "--pure")
    r["init --pure"] = code
    if code: tail(text)
    for file in ("mud.pure.toml", "build.pure.cmake"):
        if (folder / file).exists():
            shutil.copy(folder / file, OUT / f"{name}.draft.{file}")
            r["draft " + file] = code_lines(folder / file)
    if code == 0:
        r["draft: compare"] = (run(name, folder, "draft-compare", "compare")[1].strip().splitlines() or [""])[-1]
        code, text = run(name, folder, "draft-test", "test", "--pure", "--release")
        r["draft: build and tests"] = f"exit {code}, {told(tests(text))}"

    if (port / "mud.pure.toml").exists():
        for file in ("mud.pure.toml", "build.pure.cmake"):
            (folder / file).unlink(missing_ok=True)
            if (port / file).exists():
                shutil.copy(port / file, folder / file)
                shutil.copy(port / file, bare / file.replace(".pure", ""))
                r[file.replace(".pure", "")] = code_lines(port / file)
        for top in (folder, bare):
            if name in EDITS:
                file, changes = EDITS[name]
                text = (top / file).read_text(encoding="utf8")
                for a, b in changes:
                    text = text.replace(a, b)
                (top / file).write_text(text, encoding="utf8", newline="\n")
        for label, more in (("compare-dev", []), ("compare-release", ["--release"])):
            code, text = run(name, folder, label, "compare", *more)
            r[label] = (text.strip().splitlines() or [""])[-1]
            print("\n".join("    " + x[:300] for x in text.splitlines()[:60]), flush=True)
        for file in [p for p in bare.rglob("*") if p.is_file() and (p.name == "CMakeLists.txt" or p.suffix == ".cmake") and p.parent != bare]:
            file.unlink()
        (bare / "CMakeLists.txt").unlink()
        start = time.time()
        code, text = run(name, bare, "port-build", "build", "--release")
        r["port: build"], r["port: seconds"] = code, round(time.time() - start)
        if code: tail(text)
        if code == 0:
            code, text = run(name, bare, "port-test", "test", "--release")
            r["port: tests"] = f"exit {code}, {told(tests(text))}"
            for program in sorted([*(bare / ".mud/build/release/bin").glob("test_*"), *(folder / ".mud/pure/build/release/bin").glob("test_*")]) if name in ("FTXUI", "btop", "cppcheck") else []:
                if program.suffix in ("", ".exe"):  # how many cases it holds
                    done = subprocess.run([str(program)], cwd=bare, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                    lines = done.stdout.decode("utf-8", "replace").splitlines()
                    r[("draft" if "pure" in program.parts else "port") + ": cases of " + program.stem] = [x for x in lines if re.search(r"^\[=+\] .* ran|PASSED|FAILED|^Number of tests|^Tests failed", x)]
            code, text = run(name, bare, "port-install", "install", "--prefix", "dist")
            r["port: install"] = code
            if code: tail(text)
    (OUT / f"{name}.json").write_text(json.dumps(r, indent=1))
    print(json.dumps(r, indent=1), flush=True)


OUT.mkdir(exist_ok=True)
WORK.mkdir(parents=True, exist_ok=True)
for n in sys.argv[1:]:
    if platform.system() not in P[n][2]:
        continue
    print("::group::" + n, flush=True)
    try:
        project(n)
    except Exception as e:  # the others still run
        print(f"{n}: {e!r}", flush=True)
    print("::endgroup::", flush=True)
