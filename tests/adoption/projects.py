"""Adoption of real projects (docs/adopting.md): install what the project's own README or CI
installs, check that plain CMake builds it, then run `mud init` and `mud build` with nothing
else, and for some `mud add` one library of the index and build again.

    python3 tests/adoption/projects.py --mud build/mud --project weechat --work <folder>

Writes one row (results.py). Exits 0 once there is one, whatever it says: results.py, which merges
the rows of a run, decides whether mud did worse. `--list` prints the projects tried on this
system, `--key` what the result of plain CMake depends on.

With `--cache <folder>` a build of plain CMake that worked is remembered there: the project and
what is installed are pinned, so on the same image of the machine it says the same again. It is
measured anew whenever mud fails, so that no failure is mud's by an old result."""

import argparse
import hashlib
import inspect
import json
import os
import platform
import re
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import results

HERE = Path(__file__).resolve().parent
OUTPUT = 'json {"a":1}'
LIMIT = 20 * 60  # seconds, for one command
VCPKG = "93b43bed9b476f9a4d0b49137cb3f419073f2dfe"  # 2026-12-25
CLANG_CL = r"echo %VCINSTALLDIR%Tools\Llvm\x64\bin\clang-cl.exe"

# One entry per project: where to get it, what to install on each platform (`apt`, `brew`,
# `vcpkg` ports; None or absent: the platform is not tried), environment variables the README
# sets, as shell commands run after the install (`env_commands`), CMake options its instructions
# give (`options`), and the index library `mud add` moves to mud, if any (`add`; by platform where
# another build is too long).
PROJECTS = {
    "weechat": {
        "repo": "https://github.com/weechat/weechat", "ref": "v4.10.6",
        "apt": ["pkgconf", "gettext", "zlib1g-dev", "libgcrypt20-dev", "libgnutls28-dev",
                "libzstd-dev", "libcjson-dev", "libcurl4-gnutls-dev", "libncurses-dev",
                "libsodium-dev", "libargon2-dev",
                "libaspell-dev", "libperl-dev", "python3-dev", "ruby-dev", "liblua5.4-dev",
                "tcl8.6-dev", "guile-3.0-dev", "php-dev", "libphp-embed"],
        # As its own CI on macOS: Homebrew's php has no libphp to link.
        "brew": ["pkg-config", "aspell", "cjson", "guile", "lua", "ruby", "gnutls",
                 "libgcrypt", "zstd"],
        "options": {"brew": {"ENABLE_PHP": False}},
        "add": {"apt": "zstd"},
    },
    "xournalpp": {
        "repo": "https://github.com/xournalpp/xournalpp", "ref": "v1.3.8",
        "apt": ["gettext", "libgtk-3-dev", "libpoppler-glib-dev", "librsvg2-dev",
                "portaudio19-dev", "libsndfile1-dev", "liblua5.3-dev", "libzip-dev",
                "libgtksourceview-4-dev", "libqpdf-dev", "libzstd-dev", "help2man"],
    },
    "timg": {
        "repo": "https://github.com/hzeller/timg", "ref": "v1.6.3",
        "apt": ["pkg-config", "libdeflate-dev", "libgraphicsmagick++-dev", "libturbojpeg-dev",
                "libexif-dev", "libsixel-dev", "librsvg2-dev", "libcairo-dev",
                "libpoppler-glib-dev", "libavcodec-dev", "libavformat-dev", "libavdevice-dev",
                "libavutil-dev", "libswscale-dev"],
        "brew": ["pkg-config", "graphicsmagick", "webp", "libdeflate", "libsixel", "ffmpeg",
                 "jpeg-turbo", "libexif", "libpng", "librsvg", "cairo", "poppler"],
        "add": "libdeflate",
    },
    "mosquitto": {
        "repo": "https://github.com/eclipse-mosquitto/mosquitto", "ref": "v2.1.4",
        "apt": ["pkgconf", "libssl-dev", "libcjson-dev", "libsqlite3-dev", "libgmock-dev",
                "xsltproc", "docbook-xsl", "libedit-dev", "libargon2-dev",
                "libmicrohttpd-dev", "libcunit1-dev"],
        "brew": ["cjson", "googletest", "libedit", "libmicrohttpd", "openssl@3", "argon2",
                 "sqlite", "docbook-xsl", "cunit"],
        "env_commands": {"brew": {"OPENSSL_ROOT_DIR": "brew --prefix openssl@3",
                                  # Homebrew's docbook, for the man pages.
                                  "XML_CATALOG_FILES": 'echo "$(brew --prefix)/etc/xml/catalog"'}},
        # Its own vcpkg.json lists the ports: vcpkg's manifest mode installs them.
        "vcpkg": [], "needs_vcpkg": True,
        "add": "cjson",
    },
    "endless-sky": {
        "repo": "https://github.com/endless-sky/endless-sky", "ref": "v0.11.4",
        "apt": ["libsdl2-dev", "libpng-dev", "libjpeg-dev", "libavif-dev", "libgl1-mesa-dev",
                "libglew-dev", "libminizip-dev", "libopenal-dev", "libmad0-dev",
                "libflac++-dev", "uuid-dev", "catch2"],
        "brew": ["mad", "libpng", "jpeg-turbo", "sdl2", "minizip", "libavif", "catch2", "flac"],
        # vcpkg's openal-soft config asks for a CMake older than the runner's CMake 4 accepts.
        # On Windows its developer readme asks for Visual Studio's Clang (its CMakeLists.txt gives
        # the compiler options that cl does not take).
        "env_commands": {"brew": {"CMAKE_POLICY_VERSION_MINIMUM": "echo 3.5"},
                         "vcpkg": {"CMAKE_POLICY_VERSION_MINIMUM": "echo 3.5",
                                   "CC": CLANG_CL, "CXX": CLANG_CL}},
        # On Windows its CMakeLists clones vcpkg and installs its own vcpkg.json. Without its
        # tests there: with them plain CMake's build does not end on GitHub's machines.
        "vcpkg": [], "options": {"vcpkg": {"BUILD_TESTING": False}},
        "add": {"apt": "libpng"},
    },
    "transmission": {
        "repo": "https://github.com/transmission/transmission", "ref": "4.1.5",
        "submodules": True,
        "apt": ["gettext", "libcurl4-openssl-dev", "libssl-dev", "libdeflate-dev",
                "libevent-dev", "libfmt-dev", "libminiupnpc-dev", "libnatpmp-dev",
                "libpsl-dev"],
        "brew": ["gettext", "libdeflate", "libevent", "libpsl", "miniupnpc", "pkgconf"],
        # Curl and a crypto library are its only hard requirements; the rest is bundled.
        "vcpkg": ["curl", "openssl"], "needs_vcpkg": True,
        # It runs any clang-tidy it finds over every file, and GitHub's machines have one: twenty
        # times the time on Linux, and errors on Windows. Its releases are built with this.
        "options": {system: {"RUN_CLANG_TIDY": False} for system in ("apt", "brew", "vcpkg")},
        "add": {"apt": "libdeflate", "brew": "libdeflate"},
    },
    "doxygen": {
        "repo": "https://github.com/doxygen/doxygen", "ref": "Release_1_18_0",
        "apt": ["flex", "bison", "python3"],
        "brew": ["bison"],
        "env_commands": {"brew": {"PATH": 'echo "$(brew --prefix bison)/bin:$PATH"'}},
        # Its README on Windows: winflexbison from Chocolatey; nothing from vcpkg.
        "vcpkg": [], "choco": ["winflexbison3"],
    },
    "tracy": {
        # Ubuntu 24.04's wayland-protocols is older than the profiler's Wayland backend needs.
        "repo": "https://github.com/wolfpld/tracy", "ref": "v0.15.1", "source": "profiler",
        "apt": None,
        "brew": ["pkg-config"],
        "vcpkg": [],
    },
    # The two package managers, with a program of our own (the folder of that name beside this
    # file) that has to run and print OUTPUT.
    "vcpkg": {
        "folder": "vcpkg", "apt": [], "brew": [], "vcpkg": [], "needs_vcpkg": True,
        "manager": "vcpkg", "add": "fmt",
    },
    "conan": {
        "folder": "conan", "apt": [], "brew": [], "vcpkg": [], "manager": "Conan", "add": "fmt",
    },
}

SYSTEMS = {"Linux": "apt", "Darwin": "brew", "Windows": "vcpkg"}
SYSTEM = platform.system()
PLATFORM = SYSTEMS[SYSTEM]


def tried_on(system):
    return [name for name, spec in PROJECTS.items() if spec.get(SYSTEMS[system]) is not None]


class Setup(Exception):
    """What the project needs could not be put on this machine: nothing is measured."""


def remove_tree(path):
    """shutil.rmtree, also of the read-only files git leaves on Windows."""
    def writable(function, name, _):
        os.chmod(name, stat.S_IWRITE)
        function(name)
    shutil.rmtree(path, onerror=writable)


def captured(args, cwd, env):
    """The exit code and output of a command, which is stopped with all it started at LIMIT: one
    that waits for a user, as a Windows program does with a message box, never ends here."""
    own_group = {} if os.name == "nt" else {"start_new_session": True}
    with tempfile.TemporaryFile() as written:
        process = subprocess.Popen(args, cwd=str(cwd), env=env, stdin=subprocess.DEVNULL,
                                   stdout=written, stderr=subprocess.STDOUT, **own_group)
        try:
            code, late = process.wait(LIMIT), ""
        except subprocess.TimeoutExpired:
            if os.name == "nt":
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)],
                               capture_output=True)
            else:
                os.killpg(process.pid, signal.SIGKILL)
            process.wait()
            code, late = 124, f"\nerror: not done after {LIMIT // 60} minutes, and stopped\n"
        written.seek(0)
        return code, written.read().decode("utf-8", "replace").replace("\r\n", "\n") + late


def run(args, cwd, env=None, quiet=False):
    print(f"$ {' '.join(map(str, args))}   (in {cwd})", flush=True)
    started = time.monotonic()
    code, output = captured(list(map(str, args)), cwd, env)
    if quiet and len(output) > 12000:
        # The errors, wherever they are: a build goes on after one, for as long as it has others.
        wrong = [line for line in output.splitlines() if re.search(r"\berror\b|FAILED", line)]
        print("\n".join(line[:400] for line in wrong[:40]) + "\n[...]\n" + output[-6000:],
              end="", flush=True)
    else:
        print(output, end="", flush=True)
    elapsed = time.monotonic() - started
    print(f"-> exit {code} in {elapsed:.1f}s", flush=True)
    return code, output, elapsed


def last_error(output):
    """The line that says why: mud's or a compiler's error, else CMake's."""
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    for pattern in (r"error: ", r".*\b(fatal )?error\b ?[A-Z]*\d*: ", r".*: error: ",
                    r"cl : Command line error", r"CMake Error", r"FAILED:"):
        found = [line for line in lines if re.match(pattern, line)]
        if found:
            return found[-1 if pattern == r"error: " else 0][:200]
    return lines[-1][:200] if lines else ""


DOWNLOAD = re.compile(r"won't retry download|download.*(failed|error)|error.*download|"
                      r"HTTP (error|status)|(returned|response).* (429|50\d)|"
                      r"Could not resolve host|Connection (reset|timed out)|early EOF|"
                      r"RPC failed", re.I)


def run_online(args, cwd, row, **options):
    """`run`, once more when a server failed: which project's fault that is, nobody can say."""
    result = run(args, cwd, **options)
    if result[0] != 0 and DOWNLOAD.search(result[1]):
        row["notes"].append("a download failed and was tried again")
        time.sleep(30)
        result = run(args, cwd, **options)
    return result


def needed(args, cwd=".", env=None):
    """A step of the setup, tried twice."""
    for attempt in range(2):
        if attempt:
            time.sleep(20)
        code, output, _ = run(args, cwd, env=env, quiet=True)
        if code == 0:
            return
    raise Setup(f"`{' '.join(map(str, args[:4]))}` failed: {last_error(output)}")


def show_lookups(source):
    """The hook's log of the failed configure, one line per lookup."""
    log = source / ".mud" / "build" / "dev" / ".mud-hook" / "requests.jsonl"
    if not log.exists():
        return
    # A line when a lookup starts and one when it ends.
    records = map(json.loads, log.read_text(encoding="utf-8").splitlines())
    for request in {record["index"]: record for record in records}.values():
        print(f"lookup {request.get('name')} depth={request.get('depth')} "
              f"answer={request.get('answer')} found={request.get('found')} "
              f"from={request.get('from')} where={request.get('where', '')}")


def show_failed_command(source, output):
    """How mud's build compiles the first file that failed: mud prints commands only with -v."""
    failed = re.search(r"^FAILED: (?:\[code=\d+\] )?(\S+)", output, re.M)
    listed = source / ".mud" / "build" / "dev" / "compile_commands.json"
    if failed and listed.exists():
        for entry in json.loads(listed.read_text(encoding="utf-8")):
            if entry.get("output") == failed[1]:
                print(f"command: {entry['command']}")


def install(spec, env, work):
    packages = spec.get(PLATFORM) or []
    if spec.get("needs_vcpkg") and (PLATFORM == "vcpkg" or spec.get("manager")):
        root = work / "vcpkg"
        root.mkdir()
        needed(["git", "init", "--quiet"], root)
        needed(["git", "fetch", "--quiet", "--depth", "1",
                "https://github.com/microsoft/vcpkg", VCPKG], root)
        needed(["git", "checkout", "--quiet", "FETCH_HEAD"], root)
        script = "bootstrap-vcpkg.bat" if os.name == "nt" else "bootstrap-vcpkg.sh"
        needed([root / script, "-disableMetrics"], root)
        env["VCPKG_ROOT"] = str(root)
        if not spec.get("manager"):
            env["CMAKE_TOOLCHAIN_FILE"] = str(root / "scripts" / "buildsystems" / "vcpkg.cmake")
    if PLATFORM == "vcpkg" and spec.get("choco"):
        needed(["choco", "install", "-y", "--no-progress", *spec["choco"]], env=env)
    if not packages:
        return
    if PLATFORM == "apt":
        needed(["sudo", "apt-get", "update", "-qq"])
        needed(["sudo", "apt-get", "install", "-y", "--no-install-recommends", *packages])
    elif PLATFORM == "brew":
        needed(["brew", "install", *packages],
               env=dict(env, HOMEBREW_NO_AUTO_UPDATE="1", HOMEBREW_NO_INSTALL_CLEANUP="1"))
    else:
        needed([Path(env["VCPKG_ROOT"]) / "vcpkg", "install", "--triplet", "x64-windows",
                *packages], env=env)


def fetch(spec, folder):
    if "folder" in spec:
        shutil.copytree(HERE / spec["folder"], folder)
        return
    clone = ["git", "clone", "--quiet", "--depth", "1", "--branch", spec["ref"]]
    if spec.get("submodules"):
        clone += ["--recurse-submodules", "--shallow-submodules"]
    needed([*clone, spec["repo"], folder])


def set_up(spec, work):
    """The environment to build in, with the project in `work`/src."""
    env = dict(os.environ)
    install(spec, env, work)
    for name, command in spec.get("env_commands", {}).get(PLATFORM, {}).items():
        env[name] = subprocess.run(command, shell=True, capture_output=True,
                                   text=True).stdout.strip()
        print(f"{name}={env[name]}")
    fetch(spec, work / "src")
    if spec.get("manager") == "Conan":
        needed(["conan", "profile", "detect", "--exist-ok"])
        needed(["conan", "install", ".", "--output-folder=build", "--build=missing",
                "-s", "build_type=Debug", "-s", "compiler.cppstd=17",
                "-c", "tools.cmake.cmaketoolchain:generator=Ninja"], work / "src")
    return env


def toolchain_of(spec, source, env):
    """What plain CMake is told, and mud finds by itself with VCPKG_ROOT or Conan's folder."""
    if spec.get("manager") == "vcpkg":
        return Path(env["VCPKG_ROOT"]) / "scripts" / "buildsystems" / "vcpkg.cmake"
    if spec.get("manager") == "Conan":
        return source / "build" / "conan_toolchain.cmake"
    return env.get("CMAKE_TOOLCHAIN_FILE")


def options_of(spec):
    return spec.get("options", {}).get(PLATFORM, {})


def plain_cmake(spec, source, work, env, row):
    """Configures and builds as the README says. Notes why when it does not build."""
    plain = work / "plain"
    if plain.exists():
        remove_tree(plain)
    configure = ["cmake", "-S", source, "-B", plain, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug"]
    if toolchain := toolchain_of(spec, source, env):
        configure.append(f"-DCMAKE_TOOLCHAIN_FILE={toolchain}")
    configure += [f"-D{name}={'ON' if value else 'OFF'}"
                  for name, value in options_of(spec).items()]
    code, output, configured = run_online(configure, work, row, env=env, quiet=True)
    built = 0.0
    if code == 0:
        code, output, built = run(["cmake", "--build", plain], work, env=env, quiet=True)
    if code == 0 and "folder" in spec:
        code, output, _ = run([plain / ("pmdemo.exe" if os.name == "nt" else "pmdemo")], work)
        code = code or int(OUTPUT not in output)
    row["plain"] = results.BUILDS if code == 0 else results.FAILS
    if code != 0:
        row["notes"].append("nothing to compare on this machine: " + last_error(output))
    if plain.exists():
        remove_tree(plain)
    return configured + built


def give_options(source, options):
    """What the user passes to CMake with -D stands in mud.toml."""
    manifest = source / "mud.toml"
    given = ", ".join(f"{name} = {str(value).lower()}" for name, value in options.items())
    text = manifest.read_text(encoding="utf-8")
    line = 'root = "CMakeLists.txt"\n'
    assert text.count(line) == 1, text
    manifest.write_text(text.replace(line, f"{line}options = {{ {given} }}\n"), encoding="utf-8")


def mud_init(mud, spec, source, env, row):
    code, output, seconds = run_online([mud, "init"], source, row, env=env)
    options = options_of(spec)
    if code != 0 and options:
        # It observes a configure and takes no option for it: the open manifest, by hand.
        row["notes"].append("`mud init`, which takes no option for its configure, stops ("
                            + last_error(output) + "): mud.toml written by hand")
        code, output, seconds = run([mud, "init", "--isolated"], source, env=env)
        if code == 0:
            with open(source / "mud.toml", "a", encoding="utf-8") as manifest:
                manifest.write('from-machine = ["*"]\n')
    if code == 0 and options:
        give_options(source, options)
    if (source / "mud.toml").exists():
        print((source / "mud.toml").read_text(encoding="utf-8"))
    return code, output, seconds


def mud_build(mud, spec, source, env, row):
    """`mud build`, or `mud run` of a program whose output is known."""
    known = "folder" in spec
    code, output, seconds = run_online([mud, "run" if known else "build"], source, row, env=env,
                                       quiet=True)
    if code == 0 and known and OUTPUT not in output:
        code = 1
    return code, output, seconds


def status_row(output, name):
    return next((line for line in output.splitlines() if line.split(" ", 1)[0] == name), "")


def move(mud, spec, library, source, env, row):
    """`mud add` and build: BUILDS, STOPS when mud names the way back and it works, or FAILS."""
    before = (source / "mud.toml").read_text(encoding="utf-8")
    code, output, _ = run_online([mud, "add", library], source, row, env=env)
    seconds = 0.0
    if code == 0:
        code, output, seconds = mud_build(mud, spec, source, env, row)
    _, status, _ = run([mud, "status"], source, env=env)
    if code == 0:
        if (manager := spec.get("manager")) and manager not in status_row(status, "nlohmann_json"):
            row["notes"].append(f"`{library}`: nlohmann_json is not {manager}'s any more")
            return results.FAILS, seconds
        if "mud store" not in status_row(status, library):
            row["notes"].append(f"`{library}` is not taken from the store")
        return results.BUILDS, seconds
    row["notes"].append(f"`{library}`: {last_error(output)}")
    if (source / "mud.toml").read_text(encoding="utf-8") != before:
        if f"mud remove {library}" not in output:
            return results.FAILS, seconds
        if run([mud, "remove", library], source, env=env)[0] != 0:
            return results.FAILS, seconds
    back = mud_build(mud, spec, source, env, row)[0] == 0
    return (results.STOPS if back else results.FAILS), seconds


def key(project):
    """What a build of plain CMake depends on: the image of the machine, the project's entry, and
    what this file does with it."""
    entry = {name: value for name, value in PROJECTS[project].items() if name != "add"}
    text = repr((entry, VCPKG)) + "".join(
        map(inspect.getsource, (install, fetch, set_up, toolchain_of, plain_cmake)))
    image = "-".join(os.environ.get(name, "none") for name in ("ImageOS", "ImageVersion"))
    return f"{project}-{image}-{hashlib.sha256(text.encode()).hexdigest()[:16]}"


def measure(project, mud, work, cache, row):
    spec = PROJECTS[project]
    started = time.monotonic()
    env = set_up(spec, work)
    times = [f"setup {time.monotonic() - started:.0f}s"]
    source = work / "src" / spec.get("source", ".")

    # Plain CMake, as the README says: when it fails, mud is not to blame.
    known = cache / "plain.json" if cache else None
    remembered = {}
    if known and known.exists():
        remembered = json.loads(known.read_text(encoding="utf-8"))
    if remembered.get("key") == key(project):
        row["plain"] = results.BUILDS
        row["notes"].append(f"plain CMake measured in run {remembered['run']}, on the same image")
    else:
        remembered = {}
        times.append(f"plain {plain_cmake(spec, source, work, env, row):.0f}s")
        if row["plain"] != results.BUILDS:
            row["times"] = ", ".join(times)
            return
        if known:
            cache.mkdir(parents=True, exist_ok=True)
            known.write_text(json.dumps({"key": key(project),
                                         "run": os.environ.get("GITHUB_RUN_ID", "?")}),
                             encoding="utf-8")

    # mud: init, then build, with nothing else.
    code, output, seconds = mud_init(mud, spec, source, env, row)
    times.append(f"init {seconds:.0f}s")
    manager = spec.get("manager")
    if code == 0 and manager:
        for package in ("fmt", "nlohmann_json"):
            if manager not in status_row(output, package):
                code, output = 1, f"error: mud init does not say that {package} is {manager}'s"
    if code == 0:
        code, output, seconds = mud_build(mud, spec, source, env, row)
        times.append(f"build {seconds:.0f}s")
        run([mud, "status"], source, env=env)
    row["times"] = ", ".join(times)
    row["mud"] = results.BUILDS if code == 0 else results.FAILS
    if code != 0:
        show_lookups(source)
        show_failed_command(source, output)
        row["notes"].append(last_error(output))
        if remembered:
            again = work / "again"
            fetch(spec, again)
            if manager == "Conan":
                shutil.copytree(source / "build", again / "build")
            plain_cmake(spec, again / spec.get("source", "."), work, env, row)
        return

    library = spec.get("add")
    if isinstance(library, dict):
        library = library.get(PLATFORM)
    if library:
        result, seconds = move(mud, spec, library, source, env, row)
        row["moves"].append((library, result))
        row["times"] += f", moved {seconds:.0f}s"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--key", action="store_true")
    parser.add_argument("--mud", type=Path)
    parser.add_argument("--project", choices=sorted(PROJECTS))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path, help="where the row goes, for results.py --merge")
    parser.add_argument("--cache", type=Path)
    args = parser.parse_args()
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")  # compilers write what they like
    if args.list:
        print(json.dumps(tried_on(SYSTEM)))
        return
    if args.key:
        print(key(args.project))
        return
    if args.project not in tried_on(SYSTEM):
        parser.error(f"{args.project} is not tried on {SYSTEM}")
    work = args.work.resolve()
    if work.exists():
        remove_tree(work)
    work.mkdir(parents=True)
    row = results.new_row(args.project, SYSTEM)
    try:
        measure(args.project, args.mud.resolve(), work, args.cache and args.cache.resolve(), row)
    except Setup as failed:
        row["notes"].append(f"not measurable here: {failed}")
    results.save(row, args.out)


if __name__ == "__main__":
    main()
