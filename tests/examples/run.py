"""Builds and runs every project of examples/ the way its README says.

    python3 tests/examples/run.py --mud build/mud --out results [--only a,b | --except a,b]
    python3 tests/examples/run.py --table results

Each example is copied to a scratch folder. All of them use one per-user folder, empty at the start,
as on a machine of somebody who tries them in turn: a library that two of them need is built for the
first, so the time of a first build depends on what ran before. The dev profile uses the committed mud.lock; the
release profile comes after `mud update`, so it uses the newest index entries instead. No step
opens a window, and a server answers itself on a port the system chooses and stops.

Exits 1 when a step failed. Python 3.11 or newer, standard library only."""

import argparse
import json
import os
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
EXAMPLES = REPO / "examples"
SYSTEM = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
BUILD_TIMEOUT = 3600
RUN_TIMEOUT = 120


@dataclass
class Example:
    name: str
    runs: list = field(default_factory=list)  # (arguments of `mud run`, text its output holds)
    tests: bool = False
    edit: str = "src/main.cpp"  # changed for the second build
    project: str = "."  # the folder `mud` runs in


LIST = [
    Example("word-count", [(["--", "sample.txt"], "fish"), (["--", "--json", "-n", "1", "sample.txt"], '"count": 9')]),
    Example("http-client", [(["--", "--self-test"], "fish/mudskipper: A fish that walks")]),
    Example("http-server", [(["--", "--check"], '200 ["buy milk"]')]),
    Example("drogon-api", [(["--", "--check"], "200 Hello, mud! (3 letters)")]),
    Example("game-loop", [(["--", "--headless"], "driver dummy: 300 frames")]),
    Example("imgui-app", [(["--", "--headless"], "a frame of more than 100 vertices")]),
    Example("tested-library", tests=True, edit="src/roman.cpp"),
    Example("two-tools", [(["--bin", "encode", "--", "hello mud"], "aGVsbG8gbXVk"),
                          (["--bin", "decode", "--", "aGVsbG8gbXVk"], "hello mud")], edit="src/base64.cpp"),
    Example("path-dependency", [([], "circle of radius 1.5: area 7.07")], edit="shapes/src/shapes.cpp",
            project="drawing"),
    Example("generated-source", [([], "8 planets, 288 moons")], edit="data/planets.csv"),
    Example("cpp23", [(["--", "2 * (3 + 4) / 4"], "= 3.5")]),
    Example("plain-c", [(["--", "src/main.c"], "came back the same")], edit="src/main.c"),
    Example("sqlite-notes", [(["--", "--check"], "1 of 3 notes")]),
    Example("protobuf-messages", [([], '"name":"Ada Lovelace"')], edit="proto/address_book.proto"),
    Example("engine-start", [([], "every part started")], tests=True, edit="shaders/camera.glsl"),
    Example("existing-cmake", [(["--", "hello"], "3610a686  hello")], edit="main.cpp"),
]


class Failed(Exception):
    pass


def remove_tree(path):
    """shutil.rmtree, also of what is read-only: the sources in the per-user folder."""
    def retry(function, name, _):
        os.chmod(Path(name).parent, stat.S_IRWXU)
        if not os.path.islink(name):  # one may lead nowhere, as MoltenVK's do
            os.chmod(name, stat.S_IRWXU)
        function(name)
    if path.exists():
        shutil.rmtree(path, onerror=retry)


class Session:
    """`mud` in one copy of an example, with a log of all it printed."""

    def __init__(self, mud, home, folder, log, jobs):
        self.mud, self.folder, self.log, self.jobs = mud, folder, log, jobs
        self.environment = {k: v for k, v in os.environ.items() if not k.startswith("MUD_")}
        # The index of this checkout, which is compiled into `mud`.
        self.environment |= {"MUD_HOME": str(home), "MUD_INDEX": "builtin", "NO_COLOR": "1"}

    def mud_command(self, *arguments, ok=(0,), timeout=BUILD_TIMEOUT):
        """The output of `mud <arguments>`, and the seconds it took."""
        if self.jobs and arguments[0] in ("build", "run", "test"):
            arguments = (arguments[0], "-j", self.jobs, *arguments[1:])
        self._write(f"$ mud {' '.join(arguments)}\n")
        started = time.monotonic()
        # A process group of its own, so that a program that does not end can be stopped with it.
        process = subprocess.Popen([self.mud, *arguments], cwd=self.folder, env=self.environment,
                                   stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                   text=True, encoding="utf-8", errors="replace",
                                   start_new_session=os.name == "posix")
        try:
            output, _ = process.communicate(timeout=timeout)
        except subprocess.TimeoutExpired:
            if os.name == "posix":
                os.killpg(process.pid, signal.SIGKILL)
            else:
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], capture_output=True)
            output, _ = process.communicate()
            self._write(output)
            raise Failed(f"`mud {' '.join(arguments)}` did not end in {timeout} s")
        seconds = time.monotonic() - started
        self._write(f"{output}-> exit {process.returncode} in {seconds:.1f} s\n")
        if process.returncode not in ok:
            raise Failed(f"`mud {' '.join(arguments)}` exits {process.returncode}")
        return output, seconds

    def expect(self, text, output, of):
        if text not in output:
            raise Failed(f"`{of}` does not print `{text}`")

    def note(self, text):
        self._write(f"# {text}\n")

    def _write(self, text):
        print(text, end="", flush=True)
        with self.log.open("a", encoding="utf-8") as log:
            log.write(text)


def contents(lock):
    """The bytes of a mud.lock, or nothing: a project without dependencies has none."""
    return lock.read_bytes() if lock.exists() else None


def edit(path):
    """Changes a file so that what is built from it is built again."""
    comment = {".proto": "// edited", ".csv": "Pluto,1188,0", ".c": "/* edited */"}.get(path.suffix, "// edited")
    with path.open("a", encoding="utf-8", newline="\n") as file:
        file.write(comment + "\n")


def run_programs(session, example, flags):
    for arguments, text in example.runs:
        output, _ = session.mud_command("run", *flags, *arguments, timeout=RUN_TIMEOUT)
        session.expect(text, output, " ".join(["mud run", *arguments]))


def check_project(session, example, profile, row):
    """A mud.toml project: build, build again with the libraries in the store, run, test, change a file, build."""
    flags = ["--release"] if profile == "release" else []
    lock = session.folder / "mud.lock"
    committed = contents(lock)
    if profile == "release":
        session.mud_command("update")

    row["build"] = "fails"
    _, row["first"] = session.mud_command("build", *flags)
    session.mud_command("clean")
    _, row["again"] = session.mud_command("build", *flags)
    row["build"] = "yes"
    if example.runs:
        row["run"] = "fails"
        run_programs(session, example, flags)
        row["run"] = "yes"
    if example.tests:
        row["test"] = "fails"
        output, _ = session.mud_command("test", *flags)
        session.expect("100% tests passed", output, "mud test")
        row["test"] = "yes"
    if example.name == "http-client":
        # GitHub may refuse a busy machine's address (exit 1); exit 2 is a failure of TLS or DNS.
        session.mud_command("run", *flags, "--", "fmtlib/fmt", ok=(0, 1), timeout=RUN_TIMEOUT)

    edit(session.root / example.edit)
    output, row["rebuild"] = session.mud_command("build", *flags)
    if "no work to do" in output:
        raise Failed(f"a change of {example.edit} builds nothing")
    if contents(lock) != committed:
        if profile == "dev":
            raise Failed("the build changed mud.lock")
        session.note("after `mud update` mud.lock is not the committed one: the index has moved on, or "
                     "a library is needed on other systems only")


def check_existing(session, example, profile, row):
    """The steps of examples/existing-cmake/README.md."""
    flags = ["--release"] if profile == "release" else []
    row["build"] = "fails"
    # Without zlib on the machine plain CMake cannot build it either, and mud says what can.
    output, row["first"] = session.mud_command("build", *flags, ok=(0, 1))
    built = "Finished" in output
    if built:
        session.expect("not isolated", output, "mud build")
        run_programs(session, example, flags)
        output, _ = session.mud_command("status")
        session.expect("ZLIB", output, "mud status")
    else:
        session.note("this machine has no zlib")
    session.expect("mud add zlib", output, "mud status")

    session.mud_command("add", "zlib")
    _, seconds = session.mud_command("build", *flags)
    if not built:
        row["first"] = seconds
    run_programs(session, example, flags)
    output, _ = session.mud_command("status")
    if "this machine" in "\n".join(line for line in output.splitlines() if line.lower().startswith("zlib")):
        raise Failed("zlib still comes from the machine after `mud add zlib`")

    session.mud_command("clean")
    for name in ("mud.toml", "mud.lock"):
        (session.folder / name).unlink()
    session.mud_command("init", "--isolated")
    output, _ = session.mud_command("build", *flags, ok=(1,))
    session.expect("mud add zlib", output, "mud build")
    session.mud_command("add", "zlib")
    output, _ = session.mud_command("build", *flags)
    if ", isolated" not in output:
        raise Failed("the build after `mud init --isolated` is not isolated")
    row["build"], row["run"] = "yes", "fails"
    run_programs(session, example, flags)
    row["run"] = "yes"
    edit(session.root / example.edit)
    _, row["rebuild"] = session.mud_command("build", *flags)


def check(example, mud, home, work, out, jobs):
    """The rows of `example`, one for each profile."""
    rows = []
    for profile in ("dev", "release"):
        print(f"\n===== {example.name}, {profile} =====", flush=True)
        root = work / profile / example.name
        shutil.copytree(EXAMPLES / example.name, root,
                        ignore=shutil.ignore_patterns(".mud", "compile_commands.json", "notes.db"))
        session = Session(mud, home, root / example.project, out / f"{example.name}-{SYSTEM}-{profile}.log", jobs)
        session.root = root
        row = {"example": example.name, "system": SYSTEM, "profile": profile}
        try:
            (check_existing if example.name == "existing-cmake" else check_project)(session, example, profile, row)
        except Failed as failure:
            row["failure"] = str(failure)
            session.note(f"FAILED: {failure}")
        locks = out / "locks" / SYSTEM / profile / example.name
        for lock in root.rglob("mud.lock"):
            if ".mud" not in lock.parts:
                (locks / lock.relative_to(root)).parent.mkdir(parents=True, exist_ok=True)
                shutil.copy(lock, locks / lock.relative_to(root))
        rows.append(row)
    return rows


def table(rows):
    order = {example.name: at for at, example in enumerate(LIST)}
    rows = sorted(rows, key=lambda row: (order[row["example"]], row["system"], row["profile"]))
    seconds = lambda row, key: f"{row[key]:.1f} s" if key in row else ""
    lines = ["| Example | System | Profile | Builds | Runs | Tests | First build | From the store | One change | Failure |",
             "|---|---|---|---|---|---|---|---|---|---|"]
    for row in rows:
        lines.append(f"| {row['example']} | {row['system']} | {row['profile']} | {row.get('build', '')} | "
                     f"{row.get('run', '')} | {row.get('test', '')} | {seconds(row, 'first')} | "
                     f"{seconds(row, 'again')} | {seconds(row, 'rebuild')} | {row.get('failure', '')} |")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--mud", type=Path)
    parser.add_argument("--out", type=Path, default=Path("results"))
    parser.add_argument("--only", default="", help="names, separated by commas")
    parser.add_argument("--except", dest="without", default="", help="names, separated by commas")
    parser.add_argument("--jobs", help="parallel jobs of each build (default: Ninja's)")
    parser.add_argument("--table", type=Path, help="print the table of the results in this folder")
    options = parser.parse_args()
    if options.table:
        files = sorted(options.table.rglob("*.json"))
        rows = [row for file in files for row in json.loads(file.read_text(encoding="utf-8"))]
        print(table(rows), end="")
        return 0

    folders = {folder.name for folder in EXAMPLES.iterdir() if folder.is_dir()}
    names = {example.name for example in LIST}
    if folders != names:
        sys.exit(f"examples/ and the list in {Path(__file__).name} differ: {', '.join(sorted(folders ^ names))}")
    only, without = ({name for name in text.split(",") if name} for text in (options.only, options.without))
    if unknown := (only | without) - names:
        sys.exit(f"no such example: {', '.join(sorted(unknown))}")
    chosen = [example for example in LIST if (not only or example.name in only) and example.name not in without]

    mud = options.mud.resolve(strict=True)
    options.out.mkdir(parents=True, exist_ok=True)
    out = options.out.resolve()
    rows = []
    base = Path(tempfile.mkdtemp(prefix="mud-examples-"))
    try:
        for example in chosen:
            work = base / "work"
            rows += check(example, mud, base / "home", work, out, options.jobs)
            (out / f"{SYSTEM}-{chosen[0].name}.json").write_text(json.dumps(rows, indent=1), encoding="utf-8")
            remove_tree(work)
    finally:
        remove_tree(base)
    print("\n" + table(rows))
    return 1 if any("failure" in row for row in rows) else 0


if __name__ == "__main__":
    sys.exit(main())
