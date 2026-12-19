"""Temporary: where the time of one mud invocation goes on the CI machine."""

import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

MUD = str(Path(sys.argv[1]).resolve())
UNIT = str(Path(sys.argv[2]).resolve())


# The environment mud runs vcvarsall.bat in (internal::windows_base_environment).
BASE_NAMES = ["SystemRoot", "SystemDrive", "windir", "ComSpec", "PATHEXT", "OS", "TEMP", "TMP",
              "USERPROFILE", "USERNAME", "USERDOMAIN", "HOMEDRIVE", "HOMEPATH", "APPDATA",
              "LOCALAPPDATA", "ProgramData", "ALLUSERSPROFILE", "PUBLIC", "ProgramFiles",
              "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles",
              "CommonProgramFiles(x86)", "CommonProgramW6432", "NUMBER_OF_PROCESSORS",
              "PROCESSOR_ARCHITECTURE", "PROCESSOR_IDENTIFIER", "PROCESSOR_LEVEL",
              "PROCESSOR_REVISION", "COMPUTERNAME"]


def timed(label, cmd, env=None, cwd=None, stream=False, repeat=1):
    times = []
    for _ in range(repeat):
        started = time.monotonic()
        if stream:
            proc = subprocess.Popen(cmd, env=env, cwd=cwd, stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, text=True, errors="replace")
            for line in proc.stdout:
                print(f"    {time.monotonic() - started:7.2f} {line.rstrip()[:200]}")
            proc.wait()
            code = proc.returncode
        else:
            code = subprocess.run(cmd, env=env, cwd=cwd, capture_output=True).returncode
        times.append(time.monotonic() - started)
    print(f"{label}: exit {code}, " + ", ".join(f"{t:.2f}s" for t in times), flush=True)


def mud_session(scratch, where):
    print(f"--- mud on {where}: {scratch}", flush=True)
    home = scratch / "home"
    env = dict(os.environ, MUD_HOME=str(home), NO_COLOR="1",
               MUD_CMAKE=shutil.which("cmake"), MUD_NINJA=shutil.which("ninja"))
    timed("mud new", [MUD, "new", "hello"], env=env, cwd=scratch)
    project = scratch / "hello"
    timed("mud -v build, cold home", [MUD, "-v", "build"], env=env, cwd=project, stream=True)
    timed("mud build, nothing changed x3", [MUD, "build"], env=env, cwd=project, repeat=3)
    timed("mud -v build, nothing changed", [MUD, "-v", "build"], env=env, cwd=project, stream=True)
    (project / "src" / "main.cpp").write_text((project / "src" / "main.cpp").read_text() + "\n// x\n")
    timed("mud -v build, one file changed", [MUD, "-v", "build"], env=env, cwd=project, stream=True)
    timed("mud new second", [MUD, "new", "second"], env=env, cwd=scratch)
    timed("mud -v build, warm home, new project", [MUD, "-v", "build"], env=env,
          cwd=scratch / "second", stream=True)
    timed("mud run", [MUD, "run"], env=env, cwd=scratch / "second")
    timed("mud clean", [MUD, "clean"], env=env, cwd=scratch / "second")



def main():
    print("cpu", os.cpu_count(), "TEMP", tempfile.gettempdir(), "cwd", os.getcwd())
    for drive in "CD":
        try:
            usage = shutil.disk_usage(f"{drive}:\\")
            print(f"drive {drive}: free {usage.free / 1e9:.0f} GB")
        except OSError:
            pass
    timed("cmd /c exit x10", ["cmd", "/d", "/c", "exit"], repeat=10)
    timed("mud --version x5", [MUD, "--version"], repeat=5)
    timed("mud_unit --version x3", [UNIT, "--version"], repeat=3)
    scratch = Path(tempfile.mkdtemp(prefix="mudprof-"))
    for i in range(3):
        copy = scratch / f"copy{i}.exe"
        started = time.monotonic()
        shutil.copyfile(UNIT, copy)
        copied = time.monotonic() - started
        timed(f"fresh copy {i} of mud_unit (copy {copied:.2f}s) --version", [str(copy), "--version"])
        timed(f"same copy {i} again", [str(copy), "--version"])
    link = Path(UNIT).parent / "profile-link.exe"
    try:
        os.link(UNIT, link)
        timed("hard link to mud_unit --version", [str(link), "--version"])
    finally:
        link.unlink(missing_ok=True)

    vswhere = os.path.expandvars(r"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe")
    timed("vswhere x3", [vswhere, "-latest", "-products", "*", "-requires",
                          "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-format", "json",
                          "-utf8", "-nologo"], repeat=3)
    install = subprocess.run([vswhere, "-latest", "-property", "installationPath"],
                             capture_output=True, text=True).stdout.strip()
    vcvars = Path(install) / "VC" / "Auxiliary" / "Build" / "vcvarsall.bat"
    root = os.environ.get("SystemRoot", r"C:\Windows")
    base = {k: os.environ[k] for k in BASE_NAMES if os.environ.get(k)}
    base["PATH"] = (f"{root}\\System32;{root};{root}\\System32\\Wbem;"
                    f"{root}\\System32\\WindowsPowerShell\\v1.0\\")
    base["VSCMD_SKIP_SENDTELEMETRY"] = "1"
    line = f'cmd /d /s /u /c ""{vcvars}" x64 >nul && set"'
    timed("vcvarsall, the job's environment", line, repeat=2)
    timed("vcvarsall, mud's environment", line, env=base, repeat=2)
    timed("vcvarsall, mud's environment and the job's PATH", line,
          env=dict(base, PATH=os.environ["PATH"]))
    init = Path(install) / "VC" / "vcpkg" / "vcpkg-init.cmd"
    print(f"--- {init}")
    print(init.read_text(errors="replace")[:12000])
    print("---")
    for entry in sorted((Path(install) / "VC" / "vcpkg").iterdir()):
        print("  ", entry.name)
    pwsh = shutil.which("pwsh")
    job_modules = os.environ.get("PSModulePath", "")
    for label, extra in (
        ("VCPKG_ROOT=VS's vcpkg", {"VCPKG_ROOT": str(init.parent)}),
        ("pwsh on PATH", {"PATH": base["PATH"] + ";" + str(Path(pwsh).parent)} if pwsh else {}),
        ("the job's PSModulePath without its first three entries",
         {"PSModulePath": ";".join(job_modules.split(";")[3:])}),
        ("the job's PSModulePath's first three entries",
         {"PSModulePath": ";".join(job_modules.split(";")[:3])}),
        ("VCPKG_DISABLE_REGISTRY_UPDATE and no network", {"VCPKG_DISABLE_REGISTRY_UPDATE": "1",
                                                           "VCPKG_NO_NETWORK": "1"}),
    ):
        timed(f"vcvarsall, mud's environment and {label}", line, env=dict(base, **extra))
    timed("vcpkg-init.cmd alone, mud's environment",
          f'cmd /d /s /c ""{init}""', env=base, stream=True)
    probe = scratch / "probe.c"
    probe.write_text("int x = _MSC_VER;\n")
    timed("cl /EP x3", ["cl", "/nologo", "/EP", "/TP", str(probe)], repeat=3)

    if os.environ.get("PROFILE_ONLY_VCVARS"):
        return
    mud_session(scratch, "C: temp")
    if os.environ.get("RUNNER_TEMP"):
        other = Path(tempfile.mkdtemp(prefix="mudprof-", dir=os.environ["RUNNER_TEMP"]))
        mud_session(other, "D: runner temp")
        shutil.rmtree(other, ignore_errors=True)
    plain = scratch / "plain"
    plain.mkdir()
    (plain / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.20)\nproject(p CXX)\n"
                                          "add_executable(p main.cpp)\n")
    (plain / "main.cpp").write_text("int main() { return 0; }\n")
    timed("plain cmake configure", ["cmake", "-S", str(plain), "-B", str(plain / "b"), "-G",
                                    "Ninja"], stream=True)
    timed("plain cmake configure again", ["cmake", "-S", str(plain), "-B", str(plain / "b")])
    timed("plain cmake build", ["cmake", "--build", str(plain / "b")], stream=True)
    shutil.rmtree(scratch, ignore_errors=True)


main()
