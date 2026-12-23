"""Adoption of real projects (docs/adopting.md): install what the project's own README or CI
installs, check that plain CMake builds it, then run `mud init` and `mud build` with nothing
else, and for some `mud add` one library of the index and build again.

    python3 tests/adoption/projects.py --mud build/mud --project weechat --work <folder>

Writes one row to $GITHUB_STEP_SUMMARY when set. Exit codes: 0 when mud built it, 1 when mud
did not, 2 when plain CMake did not (so mud is not to blame), 3 for a usage error."""

import argparse
import os
import platform
import shutil
import stat
import subprocess
import sys
import time
from pathlib import Path

# One entry per project: where to get it, what to install on each platform (`apt`, `brew`,
# `vcpkg` ports; None: the platform is not tried), environment variables the README sets, as
# shell commands run after the install (`env_commands`), and the index library `mud add` moves
# to mud, if any.
PROJECTS = {
    "weechat": {
        "repo": "https://github.com/weechat/weechat", "ref": "v4.10.6",
        "apt": ["pkgconf", "gettext", "zlib1g-dev", "libgcrypt20-dev", "libgnutls28-dev",
                "libzstd-dev", "libcjson-dev", "libcurl4-gnutls-dev", "libncurses-dev",
                "libsodium-dev", "libargon2-dev",
                "libaspell-dev", "libperl-dev", "python3-dev", "ruby-dev", "liblua5.4-dev",
                "tcl8.6-dev", "guile-3.0-dev", "php-dev", "libphp-embed"],
        "brew": ["pkg-config", "aspell", "cjson", "guile", "lua", "ruby", "php", "gnutls",
                 "libgcrypt", "zstd"],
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
        "vcpkg": [], "vcpkg_toolchain": True,
        "add": "cjson",
    },
    "endless-sky": {
        "repo": "https://github.com/endless-sky/endless-sky", "ref": "v0.11.4",
        "apt": ["libsdl2-dev", "libpng-dev", "libjpeg-dev", "libavif-dev", "libgl1-mesa-dev",
                "libglew-dev", "libminizip-dev", "libopenal-dev", "libmad0-dev",
                "libflac++-dev", "uuid-dev", "catch2"],
        "brew": ["mad", "libpng", "jpeg-turbo", "sdl2", "minizip", "libavif", "catch2", "flac"],
        # vcpkg's openal-soft config asks for a CMake older than the runner's CMake 4 accepts.
        "env_commands": {"brew": {"CMAKE_POLICY_VERSION_MINIMUM": "echo 3.5"},
                         "vcpkg": {"CMAKE_POLICY_VERSION_MINIMUM": "echo 3.5"}},
        # On Windows its CMakeLists clones vcpkg and installs its own vcpkg.json.
        "vcpkg": [],
    },
    "transmission": {
        "repo": "https://github.com/transmission/transmission", "ref": "4.1.5",
        "submodules": True,
        "apt": ["gettext", "libcurl4-openssl-dev", "libssl-dev", "libdeflate-dev",
                "libevent-dev", "libfmt-dev", "libminiupnpc-dev", "libnatpmp-dev",
                "libpsl-dev"],
        "brew": ["gettext", "libdeflate", "libevent", "libpsl", "miniupnpc", "pkgconf"],
        # Curl and a crypto library are its only hard requirements; the rest is bundled.
        "vcpkg": ["curl", "openssl"],
        "add": "libdeflate",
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
}

PLATFORM = {"Linux": "apt", "Darwin": "brew", "Windows": "vcpkg"}[platform.system()]


def remove_tree(path):
    """shutil.rmtree, also of the read-only files git leaves on Windows."""
    def writable(function, name, _):
        os.chmod(name, stat.S_IWRITE)
        function(name)
    shutil.rmtree(path, onerror=writable)


def run(args, cwd, env=None, check=False, quiet=False):
    print(f"$ {' '.join(map(str, args))}   (in {cwd})", flush=True)
    started = time.monotonic()
    result = subprocess.run(list(map(str, args)), cwd=str(cwd), env=env, capture_output=True,
                            text=True, errors="replace")
    output = result.stdout + result.stderr
    print(output[-6000:] if quiet else output, end="", flush=True)
    elapsed = time.monotonic() - started
    print(f"-> exit {result.returncode} in {elapsed:.1f}s", flush=True)
    if check and result.returncode != 0:
        sys.exit(f"step failed: {' '.join(map(str, args))}")
    return result.returncode, output, elapsed


def last_error(output):
    """The line that says why, for the summary: mud's `error:` line, else CMake's."""
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    for prefix in ("error: ", "CMake Error", "FAILED:"):
        found = [line for line in lines if line.startswith(prefix)]
        if found:
            return found[-1][:200]
    return lines[-1][:200] if lines else ""


def summary(project, result, detail):
    line = f"| {project} | {platform.system()} | {result} | {detail} |\n"
    print(line, flush=True)
    path = os.environ.get("GITHUB_STEP_SUMMARY")
    if path:
        with open(path, "a", encoding="utf-8") as out:
            out.write("| project | platform | result | detail |\n|---|---|---|---|\n" + line)


def show_lookups(source):
    """The hook's log of the failed configure, one line per lookup."""
    log = source / ".mud" / "build" / "dev" / ".mud-hook" / "requests.jsonl"
    if not log.exists():
        return
    import json
    # A line when a lookup starts and one when it ends.
    records = map(json.loads, log.read_text(encoding="utf-8").splitlines())
    for request in {record["index"]: record for record in records}.values():
        print(f"lookup {request.get('name')} depth={request.get('depth')} "
              f"answer={request.get('answer')} found={request.get('found')} "
              f"from={request.get('from')} where={request.get('where', '')}")


def install(spec, env):
    packages = spec.get(PLATFORM) or []
    if PLATFORM == "vcpkg" and (packages or spec.get("vcpkg_toolchain")):
        env["CMAKE_TOOLCHAIN_FILE"] = str(
            Path(env["VCPKG_ROOT"]) / "scripts" / "buildsystems" / "vcpkg.cmake")
    if PLATFORM == "vcpkg" and spec.get("choco"):
        run(["choco", "install", "-y", "--no-progress", *spec["choco"]], ".", env=env,
            check=True, quiet=True)
    if not packages:
        return
    if PLATFORM == "apt":
        run(["sudo", "apt-get", "update", "-qq"], ".", check=True, quiet=True)
        run(["sudo", "apt-get", "install", "-y", "--no-install-recommends", *packages], ".",
            check=True, quiet=True)
    elif PLATFORM == "brew":
        brew_env = dict(env, HOMEBREW_NO_AUTO_UPDATE="1", HOMEBREW_NO_INSTALL_CLEANUP="1")
        run(["brew", "install", *packages], ".", env=brew_env, check=True, quiet=True)
    else:
        root = Path(env["VCPKG_ROOT"])
        run([root / "vcpkg", "install", "--triplet", "x64-windows", *packages], ".", env=env,
            check=True, quiet=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mud", required=True)
    parser.add_argument("--project", required=True, choices=sorted(PROJECTS))
    parser.add_argument("--work", required=True)
    args = parser.parse_args()
    spec = PROJECTS[args.project]
    if spec.get(PLATFORM) is None:
        print(f"{args.project} is not tried on {platform.system()}")
        sys.exit(3)
    mud = Path(args.mud).resolve()
    work = Path(args.work).resolve()
    if work.exists():
        remove_tree(work)
    work.mkdir(parents=True)
    env = dict(os.environ)
    started = time.monotonic()
    install(spec, env)
    for name, command in spec.get("env_commands", {}).get(PLATFORM, {}).items():
        env[name] = subprocess.run(command, shell=True, capture_output=True,
                                   text=True).stdout.strip()
        print(f"{name}={env[name]}")
    clone = ["git", "clone", "--quiet", "--depth", "1", "--branch", spec["ref"]]
    if spec.get("submodules"):
        clone += ["--recurse-submodules", "--shallow-submodules"]
    run([*clone, spec["repo"], work / "src"], work, check=True)
    source = work / "src" / spec.get("source", ".")
    installed = time.monotonic() - started

    # Plain CMake, as the README says: when it fails, mud is not to blame.
    plain = work / "plain"
    configure = ["cmake", "-S", source, "-B", plain, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Debug"]
    if "CMAKE_TOOLCHAIN_FILE" in env:
        configure.append(f"-DCMAKE_TOOLCHAIN_FILE={env['CMAKE_TOOLCHAIN_FILE']}")
    code, output, plain_configure = run(configure, work, env=env, quiet=True)
    plain_build = 0.0
    if code == 0:
        code, output, plain_build = run(["cmake", "--build", plain], work, env=env, quiet=True)
    if code != 0:
        summary(args.project, "plain CMake fails", last_error(output))
        sys.exit(2)
    remove_tree(plain)

    # mud: init, then build, with nothing else.
    code, output, init_time = run([mud, "init"], source, env=env)
    if (source / "mud.toml").exists():
        print((source / "mud.toml").read_text(encoding="utf-8"))
    if code != 0:
        summary(args.project, "mud init fails", last_error(output))
        sys.exit(1)
    code, output, build_time = run([mud, "build"], source, env=env, quiet=True)
    run([mud, "status"], source, env=env)
    if code != 0:
        show_lookups(source)
        summary(args.project, "mud build fails", last_error(output))
        sys.exit(1)
    detail = (f"plain {plain_configure + plain_build:.0f}s; mud init {init_time:.0f}s + "
              f"build {build_time:.0f}s (install and clone {installed:.0f}s)")

    library = spec.get("add")
    if library:
        code, output, _ = run([mud, "add", library], source, env=env)
        if code == 0:
            code, output, add_build = run([mud, "build"], source, env=env, quiet=True)
            run([mud, "status"], source, env=env)
        if code != 0:
            summary(args.project, f"built; `mud add {library}` then build fails",
                    detail + "; " + last_error(output))
            sys.exit(1)
        detail += f"; `mud add {library}` + build {add_build:.0f}s"
    summary(args.project, "built", detail)


if __name__ == "__main__":
    main()
