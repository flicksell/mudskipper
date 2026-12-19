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
import subprocess
import sys
import time
from pathlib import Path

# One entry per project: where to get it, what to install on each platform (`apt`, `brew`,
# `vcpkg` ports; None: the platform is not tried), environment variables the README sets, as
# shell commands run after the install (`env_commands`), and the index library `mud add` moves
# to mud, if any.
PROJECTS = {}

PLATFORM = {"Linux": "apt", "Darwin": "brew", "Windows": "vcpkg"}[platform.system()]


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


def install(spec, env):
    packages = spec.get(PLATFORM) or []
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
        env["CMAKE_TOOLCHAIN_FILE"] = str(root / "scripts" / "buildsystems" / "vcpkg.cmake")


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
        shutil.rmtree(work)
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
    shutil.rmtree(plain)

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
