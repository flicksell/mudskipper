#!/usr/bin/env python3
"""Library corpus runner for mudskipper.

Measures how many libraries from corpus/libraries.toml build and run cleanly
with `mud`, in default (indexed) or `--bare` (no-recipe) mode.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import Any

try:
    import tomllib
except ImportError as exc:
    sys.stderr.write(f"error: Python 3.11+ with tomllib is required ({exc})\n")
    raise SystemExit(1)

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPT_DIR = Path(__file__).resolve().parent
DEFAULT_CORPUS = REPO_ROOT / "corpus" / "libraries.toml"
DEFAULT_CONSUMERS = SCRIPT_DIR / "consumers.toml"
DEFAULT_CONSUMERS_DIR = SCRIPT_DIR / "consumers"
DEFAULT_REGISTRY = REPO_ROOT / "registry"

BARE_ALLOWED_KEYS = frozenset(
    {
        "name",
        "version",
        "source",
        "git",
        "tag",
        "branch",
        "rev",
        "commit",
        "url",
        "sha256",
        "find",
        "repositories",
    }
)

HEX40_RE = re.compile(r"^[0-9a-fA-F]{40}$")
ANSI_RE = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")
RUNNING_LINE_RE = re.compile(r"^\s*Running\s+(.+?)\s*$")

DARWIN_PLATFORM_EXACT = frozenset(
    {
        "/usr/lib/libSystem.B.dylib",
        "/usr/lib/libc++.1.dylib",
        "/usr/lib/libc++abi.dylib",
        "/usr/lib/libobjc.A.dylib",
    }
)
DARWIN_PLATFORM_PREFIXES = (
    "/System/Library/Frameworks/",
    "/System/Library/PrivateFrameworks/",
    "/usr/lib/system/",
)

# The dynamic loader and the kernel's virtual library: never a dependency's doing.
LINUX_LOADER_PREFIXES = ("linux-vdso.so", "linux-gate.so", "ld-linux", "ld-musl")

# The C and C++ runtime and toolchain libraries mud counts as the platform's on Linux, as in
# kRuntimeLibraries of src/inspect/checks.cpp. A name that ends in '*' is a prefix. The
# libraries of the system allowlist come from mud's own system .pc folder
# (platform_libraries_of).
LINUX_RUNTIME_LIBRARIES = (
    "c", "c_nonshared", "m", "mvec", "dl", "pthread", "rt", "resolv", "util", "anl", "crypt",
    "BrokenLocale", "thread_db", "ld-linux*", "gcc", "gcc_s", "gcc_eh", "stdc++", "stdc++fs",
    "stdc++exp", "supc++", "atomic", "quadmath", "gomp", "itm", "ssp", "ssp_nonshared", "asan",
    "ubsan", "tsan", "lsan", "hwasan", "c++", "c++abi", "unwind", "omp", "clang_rt.*",
    "gfortran", "nsl",
)

PC_LIB_FLAG_RE = re.compile(r"(?:^|\s)-l(\S+)")


def library_name(filename: str) -> str:
    """The name -l takes for a library file name (library_name in src/inspect/checks.cpp)."""
    name = filename
    so = name.find(".so")
    if so != -1 and (so + 3 == len(name) or name[so + 3] == "."):
        name = name[:so]
    else:
        while "." in name and name.rsplit(".", 1)[1].isdigit():
            name = name.rsplit(".", 1)[0]
        for suffix in (".a", ".so", ".dylib", ".tbd", ".lib", ".dll"):
            if name.endswith(suffix):
                name = name[: -len(suffix)]
                break
    if name.startswith("lib") and len(name) > 3:
        name = name[3:]
    return name


def name_matches(name: str, patterns: Any) -> bool:
    for pattern in patterns:
        if pattern.endswith("*") and name.startswith(pattern[:-1]):
            return True
        if name == pattern:
            return True
    return False


def platform_libraries_of(mud_home: Path) -> list[str]:
    """The libraries the .pc files of mud's system .pc folder link: the system allowlist's."""
    names: set[str] = set()
    folder = mud_home / "pkgconfig" / "system"
    if not folder.is_dir():
        return []
    for pc in sorted(folder.glob("*.pc")):
        try:
            text = pc.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        for line in text.splitlines():
            stripped = line.strip()
            if stripped.startswith("Libs:") or stripped.startswith("Libs.private:"):
                for flag in PC_LIB_FLAG_RE.findall(stripped.split(":", 1)[1]):
                    if "$" not in flag:
                        names.add(flag)
    return sorted(names)


def is_platform_library(path: str, platform_libraries: Any) -> bool:
    name = library_name(os.path.basename(path))
    return name_matches(name, LINUX_RUNTIME_LIBRARIES) or name_matches(name, platform_libraries)


LOOKUP_ERROR_PATTERNS = (
    re.compile(r"find_package", re.IGNORECASE),
    re.compile(r"FetchContent", re.IGNORECASE),
    re.compile(r"pkg-config", re.IGNORECASE),
    re.compile(r"find_library", re.IGNORECASE),
    re.compile(r"maps to nothing", re.IGNORECASE),
    re.compile(r"not in the index", re.IGNORECASE),
    re.compile(r"does not satisfy", re.IGNORECASE),
    re.compile(r"refused", re.IGNORECASE),
    re.compile(r"optional lookup", re.IGNORECASE),
    re.compile(r"not given", re.IGNORECASE),
    re.compile(r"cycle", re.IGNORECASE),
    re.compile(r"leak", re.IGNORECASE),
)

ERROR_HINT_PATTERNS = (
    re.compile(r"^\s*error:", re.IGNORECASE),
    re.compile(r"fatal error:", re.IGNORECASE),
    re.compile(r"CMake Error", re.IGNORECASE),
    re.compile(r"undefined reference", re.IGNORECASE),
    re.compile(r"Undefined symbols", re.IGNORECASE),
    re.compile(r":\d+:\d+:\s*error:", re.IGNORECASE),
)

TRANSIENT_NETWORK_PATTERNS = (
    re.compile(r"Failed to connect to", re.IGNORECASE),
    re.compile(r"Couldn't connect to server", re.IGNORECASE),
    re.compile(r"Connection reset by peer", re.IGNORECASE),
    re.compile(r"Connection timed out", re.IGNORECASE),
    re.compile(r"Operation timed out", re.IGNORECASE),
    re.compile(r"Could not resolve host", re.IGNORECASE),
    re.compile(r"Recv failure", re.IGNORECASE),
    re.compile(r"TLS connect error", re.IGNORECASE),
    re.compile(r"Empty reply from server", re.IGNORECASE),
    re.compile(r"HTTP/2 stream", re.IGNORECASE),
    re.compile(r"curl:\s*\((?:6|7|28|35|52|56)\)", re.IGNORECASE),
    re.compile(r"The requested URL returned error:\s*50[0234]", re.IGNORECASE),
)

NETWORK_RETRY_DELAYS = (2.0, 5.0, 10.0)


def is_transient_network_error(stderr: str, stdout: str) -> bool:
    combined = strip_ansi(stderr) + "\n" + strip_ansi(stdout)
    return any(pat.search(combined) for pat in TRANSIENT_NETWORK_PATTERNS)


class RunnerError(Exception):
    """Fatal runner configuration or setup failure (exit code 1)."""


def strip_ansi(text: str) -> str:
    return ANSI_RE.sub("", text)


def format_toml_key(key: str) -> str:
    if re.match(r"^[A-Za-z0-9_-]+$", key):
        return key
    return json.dumps(key)


def format_toml_value(value: Any) -> str:
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        return repr(value)
    if isinstance(value, str):
        return json.dumps(value)
    if isinstance(value, list):
        return "[" + ", ".join(format_toml_value(item) for item in value) + "]"
    if isinstance(value, dict):
        pairs = ", ".join(
            f"{format_toml_key(k)} = {format_toml_value(v)}" for k, v in value.items()
        )
        return "{ " + pairs + " }"
    raise RunnerError(f"unsupported TOML value type: {type(value).__name__}")


def dump_toml(data: dict[str, Any]) -> str:
    lines: list[str] = []
    tables: list[tuple[str, dict[str, Any]]] = []
    for key, value in data.items():
        if isinstance(value, dict):
            tables.append((key, value))
        else:
            lines.append(f"{format_toml_key(key)} = {format_toml_value(value)}")
    for key, table in tables:
        if lines:
            lines.append("")
        lines.append(f"[{format_toml_key(key)}]")
        for sub_key, sub_val in table.items():
            lines.append(f"{format_toml_key(sub_key)} = {format_toml_value(sub_val)}")
    return "\n".join(lines) + "\n"


def load_toml_file(path: Path) -> dict[str, Any]:
    try:
        with path.open("rb") as fh:
            return tomllib.load(fh)
    except OSError as exc:
        raise RunnerError(f"cannot read {path}: {exc}") from exc
    except tomllib.TOMLDecodeError as exc:
        raise RunnerError(f"invalid TOML in {path}: {exc}") from exc


def load_corpus(corpus_path: Path) -> list[dict[str, Any]]:
    data = load_toml_file(corpus_path)
    libs = data.get("library")
    if not isinstance(libs, list):
        raise RunnerError(f"{corpus_path} does not contain a [[library]] array")
    return sorted(libs, key=lambda item: int(item.get("rank", 0)))


def load_consumers(consumers_path: Path) -> dict[str, dict[str, Any]]:
    if not consumers_path.exists():
        return {}
    data = load_toml_file(consumers_path)
    consumers = data.get("consumers", {})
    if not isinstance(consumers, dict):
        raise RunnerError(f"{consumers_path} must define a [consumers.*] table")
    for name, entry in consumers.items():
        own = entry.get("timeout") if isinstance(entry, dict) else None
        if own is not None and (not isinstance(own, int) or isinstance(own, bool) or own < 1):
            raise RunnerError(
                f"{consumers_path}: consumers.{name}.timeout must be a positive number of seconds"
            )
    return consumers


def load_registry_index(registry_dir: Path | None) -> dict[str, Path]:
    packages: dict[str, Path] = {}
    if registry_dir is None or not registry_dir.is_dir():
        return packages
    for toml_path in sorted(registry_dir.rglob("*.toml")):
        data = load_toml_file(toml_path)
        name = data.get("name")
        if isinstance(name, str) and name:
            packages[name] = toml_path
    return packages


def prepare_bare_registry(source_registry: Path | None, dest_dir: Path) -> int:
    dest_dir.mkdir(parents=True, exist_ok=True)
    if source_registry is None or not source_registry.is_dir():
        return 0
    count = 0
    for toml_path in sorted(source_registry.rglob("*.toml")):
        rel = toml_path.relative_to(source_registry)
        out_path = dest_dir / rel
        out_path.parent.mkdir(parents=True, exist_ok=True)
        data = load_toml_file(toml_path)
        if isinstance(data.get("name"), str) and data["name"]:
            stripped = {k: v for k, v in data.items() if k in BARE_ALLOWED_KEYS}
            out_path.write_text(dump_toml(stripped), encoding="utf-8")
            count += 1
        else:
            shutil.copy2(toml_path, out_path)
    return count


def render_consumer_from_entry(entry: dict[str, Any]) -> str:
    lines: list[str] = []
    for define in entry.get("defines", []):
        lines.append(f"#define {define}")
    for inc in entry.get("includes", []):
        lines.append(f"#include {inc}")
    extern_c = entry.get("extern_c_includes", [])
    if extern_c:
        lines.append('extern "C" {')
        for inc in extern_c:
            lines.append(f"#include {inc}")
        lines.append("}")
    if lines:
        lines.append("")
    body = str(entry.get("use", "return 0;")).strip("\n")
    lines.append("int main() {")
    for body_line in body.splitlines():
        lines.append(f"    {body_line}" if body_line.strip() else "")
    lines.append("}")
    return "\n".join(lines) + "\n"


def resolve_consumer_source(
    name: str,
    consumers_data: dict[str, dict[str, Any]],
    consumers_dir: Path,
) -> tuple[str, str] | None:
    cpp_file = consumers_dir / f"{name}.cpp"
    if cpp_file.is_file():
        return ("src/main.cpp", cpp_file.read_text(encoding="utf-8"))
    c_file = consumers_dir / f"{name}.c"
    if c_file.is_file():
        return ("src/main.c", c_file.read_text(encoding="utf-8"))
    entry = consumers_data.get(name)
    if isinstance(entry, dict) and (
        entry.get("includes") or entry.get("extern_c_includes")
    ):
        return ("src/main.cpp", render_consumer_from_entry(entry))
    return None


def save_failure(
    logs_dir: Path, name: str, stage: str, stdout: str, stderr: str, project: Path
) -> None:
    """Keeps what explains a failed stage: its whole output, and the lookups the project's
    configure made (`requests.json` of the dependency hook), as `<name>.<stage>.txt` and
    `<name>.<profile>.requests.json`."""
    try:
        logs_dir.mkdir(parents=True, exist_ok=True)
        (logs_dir / f"{name}.{stage}.txt").write_text(
            strip_ansi(stdout) + "\n" + strip_ansi(stderr), encoding="utf-8"
        )
        for requests in sorted(project.glob(".mud/build/*/.mud-hook/requests.json")):
            profile = requests.parent.parent.name
            shutil.copy2(requests, logs_dir / f"{name}.{profile}.requests.json")
    except OSError as exc:
        sys.stderr.write(f"warning: cannot keep the output of {name}: {exc}\n")


def library_timeout(default: int, entry: dict[str, Any] | None) -> int:
    """The per-command timeout for a library: its consumers.toml `timeout` when larger than
    the default (a build that needs longer on a small machine), 0 (none) when the default is 0."""
    if default == 0:
        return 0
    own = entry.get("timeout", 0) if isinstance(entry, dict) else 0
    return max(default, own)


def safe_package_name(lib_name: str) -> str:
    cleaned = re.sub(r"[^a-z0-9-]", "-", lib_name.lower()).strip("-")
    return f"corpus-{cleaned or 'lib'}"


def create_scratch_project(
    project_dir: Path,
    source_relpath: str,
    source_content: str,
) -> None:
    project_dir.mkdir(parents=True, exist_ok=True)
    src_path = project_dir / source_relpath
    src_path.parent.mkdir(parents=True, exist_ok=True)
    src_path.write_text(source_content, encoding="utf-8")


def build_add_command(
    mud_bin: str,
    lib: dict[str, Any],
    *,
    bare: bool,
    index_packages: dict[str, Path],
) -> tuple[list[str], str]:
    name = str(lib["name"])
    if not bare and name in index_packages:
        return ([mud_bin, "add", name], "index")

    repo = str(lib.get("repository", ""))
    commit = str(lib.get("commit", ""))
    tag = str(lib.get("tag", ""))
    cmd = [mud_bin, "add", name, "--git", repo]
    if HEX40_RE.match(commit):
        cmd.extend(["--rev", commit])
    elif tag and tag != "unverified":
        cmd.extend(["--tag", tag])
    return (cmd, "bare" if bare else "git")


def run_step(
    cmd: list[str],
    cwd: Path,
    env: dict[str, str],
    timeout: int,
) -> tuple[int, str, str, float, bool]:
    start = time.monotonic()
    try:
        proc = subprocess.run(
            cmd,
            cwd=str(cwd),
            env=env,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=timeout if timeout > 0 else None,
        )
        elapsed = time.monotonic() - start
        return (proc.returncode, proc.stdout, proc.stderr, elapsed, False)
    except subprocess.TimeoutExpired as exc:
        elapsed = time.monotonic() - start
        stdout = exc.stdout if isinstance(exc.stdout, str) else (exc.stdout or b"").decode("utf-8", "replace")
        stderr = exc.stderr if isinstance(exc.stderr, str) else (exc.stderr or b"").decode("utf-8", "replace")
        stderr = (stderr + f"\nerror: timed out after {timeout}s\n").lstrip("\n")
        return (124, stdout, stderr, elapsed, True)


def extract_error_lines(stderr: str, stdout: str, max_lines: int = 10) -> tuple[str, list[str]]:
    text = strip_ansi(stderr).strip() or strip_ansi(stdout).strip()
    if not text:
        return ("", [])
    raw_lines = [line.rstrip() for line in text.splitlines() if line.strip()]
    if not raw_lines:
        return ("", [])

    start_idx = 0
    for pattern in ERROR_HINT_PATTERNS:
        found = next((i for i, line in enumerate(raw_lines) if pattern.search(line)), None)
        if found is not None:
            start_idx = found
            break

    selected = raw_lines[start_idx : start_idx + max_lines]
    return (selected[0], selected)


def dedupe_preserve_order(items: list[str]) -> list[str]:
    seen: set[str] = set()
    out: list[str] = []
    for item in items:
        if item and item not in seen:
            seen.add(item)
            out.append(item)
    return out


def extract_refused_lookups_from_output(stderr: str) -> list[str]:
    cleaned = strip_ansi(stderr)
    found: list[str] = []
    for line in cleaned.splitlines():
        stripped = line.strip()
        if not stripped:
            continue
        if stripped.startswith(("error:", "warning:")) and any(
            pat.search(stripped) for pat in LOOKUP_ERROR_PATTERNS
        ):
            found.append(stripped)
    return dedupe_preserve_order(found)


def inspect_hook_dirs_for_refusals(hook_dirs: list[Path]) -> list[str]:
    refusals: list[str] = []
    for hook_dir in sorted(hook_dirs):
        if not hook_dir.is_dir():
            continue
        for file_path in sorted(hook_dir.rglob("*")):
            if not file_path.is_file():
                continue
            try:
                content = file_path.read_text(encoding="utf-8", errors="replace")
            except OSError:
                continue
            if file_path.suffix == ".json":
                try:
                    payload = json.loads(content)
                except json.JSONDecodeError:
                    payload = None
                if isinstance(payload, list):
                    for item in payload:
                        if isinstance(item, dict) and item.get("status") in {
                            "refused",
                            "not_found",
                            "denied",
                            "unmapped",
                        }:
                            name = item.get("name") or item.get("package") or item.get("url") or str(item)
                            refusals.append(f"{hook_dir.name}: {name} ({item.get('status')})")
                elif isinstance(payload, dict):
                    for key in ("refused", "unmapped", "not_found", "optional_not_found"):
                        vals = payload.get(key)
                        if isinstance(vals, list):
                            for v in vals:
                                refusals.append(f"{hook_dir.name}: {key} {v}")
            else:
                for line in content.splitlines():
                    low = line.lower()
                    if any(tok in low for tok in ("refused", "not_found", "unmapped", "denied")):
                        refusals.append(f"{hook_dir.name}: {line.strip()}")
    return dedupe_preserve_order(refusals)


def parse_lockfile_packages(lock_path: Path) -> list[str]:
    if not lock_path.is_file():
        return []
    try:
        with lock_path.open("rb") as fh:
            data = tomllib.load(fh)
    except (OSError, tomllib.TOMLDecodeError):
        return []

    names: set[str] = set()
    # [[package]] or [[packages]]
    for array_key in ("package", "packages", "dependency", "dependencies"):
        val = data.get(array_key)
        if isinstance(val, list):
            for entry in val:
                if isinstance(entry, dict) and isinstance(entry.get("name"), str):
                    names.add(entry["name"])
        elif isinstance(val, dict):
            for sub_key, sub_val in val.items():
                if isinstance(sub_val, dict):
                    pkg_name = sub_val.get("name")
                    names.add(pkg_name if isinstance(pkg_name, str) else sub_key)

    # Top-level package tables (e.g. [zlib])
    for key, val in data.items():
        if key in {"package", "packages", "dependency", "dependencies", "metadata"}:
            continue
        if isinstance(val, dict) and any(
            k in val for k in ("git", "url", "commit", "rev", "sha256", "source", "version")
        ):
            pkg_name = val.get("name")
            names.add(pkg_name if isinstance(pkg_name, str) else key)

    return sorted(names)


def snapshot_store_meta(store_dir: Path) -> set[Path]:
    if not store_dir.is_dir():
        return set()
    return set(store_dir.glob("*/.mud-meta.json"))


def snapshot_hook_dirs(build_dir: Path) -> set[Path]:
    if not build_dir.is_dir():
        return set()
    return {p for p in build_dir.glob("*.hook") if p.is_dir()}


def load_all_store_entries(store_dir: Path) -> list[tuple[Path, dict[str, Any]]]:
    entries: list[tuple[Path, dict[str, Any]]] = []
    if not store_dir.is_dir():
        return entries
    for meta_path in sorted(store_dir.glob("*/.mud-meta.json")):
        try:
            meta = json.loads(meta_path.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError):
            continue
        if isinstance(meta, dict):
            entries.append((meta_path, meta))
    return entries


def collect_store_facts(
    store_dir: Path,
    before_meta: set[Path],
    lib_name: str,
    lock_packages: list[str],
) -> tuple[list[str], list[dict[str, str]], list[str], list[str], list[dict[str, Any]]]:
    all_entries = load_all_store_entries(store_dir)
    by_key: dict[str, tuple[Path, dict[str, Any]]] = {}
    by_name: dict[str, list[tuple[Path, dict[str, Any]]]] = {}
    newly_built_paths: set[Path] = set()

    for meta_path, meta in all_entries:
        if meta_path not in before_meta:
            newly_built_paths.add(meta_path)
        key = meta.get("key")
        if isinstance(key, str) and key:
            by_key[key] = (meta_path, meta)
        name = meta.get("name")
        if isinstance(name, str) and name:
            by_name.setdefault(name, []).append((meta_path, meta))

    selected_paths: set[Path] = set(newly_built_paths)
    queue: list[dict[str, Any]] = []

    for meta_path, meta in all_entries:
        if meta_path in newly_built_paths:
            queue.append(meta)

    target_names = set(lock_packages) | {lib_name}
    for pkg_name in sorted(target_names):
        candidates = by_name.get(pkg_name, [])
        # Prefer newly built entry for this package; otherwise include matching store entries.
        new_candidates = [pair for pair in candidates if pair[0] in newly_built_paths]
        chosen = new_candidates if new_candidates else candidates
        for meta_path, meta in chosen:
            if meta_path not in selected_paths:
                selected_paths.add(meta_path)
                queue.append(meta)

    visited_keys: set[str] = set()
    while queue:
        meta = queue.pop(0)
        key = str(meta.get("key", ""))
        if key:
            if key in visited_keys:
                continue
            visited_keys.add(key)
        deps = meta.get("deps")
        if isinstance(deps, dict):
            for dep_key in deps.values():
                if isinstance(dep_key, str) and dep_key in by_key:
                    dep_path, dep_meta = by_key[dep_key]
                    if dep_path not in selected_paths:
                        selected_paths.add(dep_path)
                        queue.append(dep_meta)

    entry_records: list[dict[str, Any]] = []
    pulled_set: set[str] = set(lock_packages)
    tools_seen: set[tuple[str, str]] = set()
    tools_used: list[dict[str, str]] = []
    system_paths_set: set[str] = set()
    optional_refusals: list[str] = []

    for meta_path, meta in all_entries:
        if meta_path not in selected_paths:
            continue
        name = str(meta.get("name", meta_path.parent.name))
        pulled_set.add(name)
        deps = meta.get("deps") if isinstance(meta.get("deps"), dict) else {}
        for dep_name in deps.keys():
            if isinstance(dep_name, str):
                pulled_set.add(dep_name)

        entry_tools: list[dict[str, str]] = []
        raw_tools = meta.get("tools_used")
        if isinstance(raw_tools, list):
            for item in raw_tools:
                if isinstance(item, dict):
                    entry_key = str(item.get("entry", ""))
                    tool_path = str(item.get("path", ""))
                    entry_tools.append({"entry": entry_key, "path": tool_path})
                    pair = (entry_key, tool_path)
                    if pair not in tools_seen:
                        tools_seen.add(pair)
                        tools_used.append({"entry": entry_key, "path": tool_path})
                elif isinstance(item, str):
                    entry_tools.append({"entry": "", "path": item})
                    pair = ("", item)
                    if pair not in tools_seen:
                        tools_seen.add(pair)
                        tools_used.append({"entry": "", "path": item})

        entry_sys_paths: list[str] = []
        raw_sys_paths = meta.get("system_paths")
        if isinstance(raw_sys_paths, list):
            for sp in raw_sys_paths:
                if isinstance(sp, dict):
                    sp_str = f"{sp.get('entry', '')}={sp.get('path', '')}"
                    system_paths_set.add(str(sp.get("path", "")))
                else:
                    sp_str = str(sp)
                    system_paths_set.add(sp_str)
                entry_sys_paths.append(sp_str)

        entry_opt_not_found: list[str] = []
        raw_opt = meta.get("optional_not_found")
        if isinstance(raw_opt, list):
            for opt in raw_opt:
                opt_str = str(opt)
                entry_opt_not_found.append(opt_str)
                optional_refusals.append(f"{name}: optional_not_found {opt_str}")

        entry_unresolved: list[str] = []
        raw_unresolved = meta.get("unresolved_requires")
        if isinstance(raw_unresolved, list):
            for item in raw_unresolved:
                if isinstance(item, dict):
                    entry_unresolved.append(f"{item.get('file', '')} requires {item.get('module', '')}")

        entry_records.append(
            {
                "name": name,
                "version": str(meta.get("version", "")),
                "key": str(meta.get("key", "")),
                "newly_built": meta_path in newly_built_paths,
                "deps": sorted(deps.keys()),
                "tools_used": sorted(entry_tools, key=lambda t: (t["entry"], t["path"])),
                "system_paths": sorted(set(entry_sys_paths)),
                "optional_not_found": sorted(set(entry_opt_not_found)),
                "unresolved_requires": sorted(set(entry_unresolved)),
            }
        )

    pulled_set.discard(lib_name)
    tools_used.sort(key=lambda t: (t["entry"], t["path"]))
    entry_records.sort(key=lambda e: (e["name"], e["key"]))
    return (
        sorted(pulled_set),
        tools_used,
        sorted(system_paths_set),
        dedupe_preserve_order(optional_refusals),
        entry_records,
    )


def find_built_executable(project_dir: Path, lib_name: str, run_stderr: str) -> Path | None:
    cleaned = strip_ansi(run_stderr)
    for line in cleaned.splitlines():
        match = RUNNING_LINE_RE.match(line)
        if match:
            candidate = Path(match.group(1).strip())
            if not candidate.is_absolute():
                candidate = project_dir / candidate
            if candidate.is_file():
                return candidate

    pkg_name = safe_package_name(lib_name)
    for profile in ("dev", "release"):
        bin_dir = project_dir / ".mud" / "build" / profile / "bin"
        direct = bin_dir / pkg_name
        if direct.is_file():
            return direct
        if bin_dir.is_dir():
            for child in sorted(bin_dir.iterdir()):
                if child.is_file() and os.access(child, os.X_OK):
                    return child
    return None


def is_darwin_platform_lib(lib_path: str) -> bool:
    if lib_path in DARWIN_PLATFORM_EXACT:
        return True
    return any(lib_path.startswith(prefix) for prefix in DARWIN_PLATFORM_PREFIXES)


def inspect_shared_libraries(binary_path: Path | None) -> list[str]:
    """Every shared library the program loads, but the loader's own: full paths from ldd."""
    if binary_path is None or not binary_path.is_file():
        return []

    non_platform: list[str] = []
    if sys.platform == "darwin":
        otool = shutil.which("otool")
        if not otool:
            return []
        proc = subprocess.run(
            [otool, "-L", str(binary_path)],
            capture_output=True,
            text=True,
            errors="replace",
        )
        if proc.returncode != 0:
            return []
        lines = proc.stdout.splitlines()
        for line in lines[1:]:
            stripped = line.strip()
            if not stripped:
                continue
            lib_path = stripped.split(" (", 1)[0].strip()
            if not lib_path or lib_path == str(binary_path):
                continue
            if not is_darwin_platform_lib(lib_path):
                non_platform.append(lib_path)
    elif sys.platform.startswith("linux"):
        ldd = shutil.which("ldd")
        if not ldd:
            return []
        proc = subprocess.run(
            [ldd, str(binary_path)],
            capture_output=True,
            text=True,
            errors="replace",
        )
        if proc.returncode != 0:
            return []
        for line in proc.stdout.splitlines():
            stripped = line.strip()
            if not stripped or "not a dynamic executable" in stripped:
                continue
            if "=>" in stripped:
                left, right = stripped.split("=>", 1)
                right = right.strip()
                if right.startswith("not found"):
                    lib_entry = f"{left.strip()} (not found)"
                else:
                    lib_entry = right.split(" (", 1)[0].strip()
            else:
                lib_entry = stripped.split(" (", 1)[0].strip()
            if not lib_entry:
                continue
            if not os.path.basename(lib_entry).startswith(LINUX_LOADER_PREFIXES):
                non_platform.append(lib_entry)

    return sorted(set(non_platform))


def escape_md_cell(text: str, max_len: int = 100) -> str:
    compact = " ".join(text.split())
    if len(compact) > max_len:
        compact = compact[: max_len - 3] + "..."
    return compact.replace("|", "\\|")


def render_markdown_table(records: list[dict[str, Any]]) -> str:
    lines = [
        "| Rank | Library | CMake | Result | Stage | Time | Pulled | Shared Libs | Refused / Error |",
        "|---:|---|---|---|---|---:|---|---|---|",
    ]
    for rec in records:
        rank = rec["rank"]
        name = rec["name"]
        cmake = rec["cmake"]
        result = rec["result"]
        if result == "skipped":
            reason = rec.get("reason", "")
            result_label = {
                "no_cmake": "skipped (no CMake)",
                "no_index_entry": "skipped (no index entry)",
                "no_consumer": "skipped (no consumer)",
            }.get(reason, f"skipped ({reason})")
        else:
            result_label = result
        stage = rec["failed_stage"] or "-"
        seconds = f"{rec['seconds']:.1f}s"
        pulled = ", ".join(rec["pulled_packages"]) if rec["pulled_packages"] else "-"
        shared = (
            ", ".join(rec["non_platform_shared_libs"])
            if rec["non_platform_shared_libs"]
            else "-"
        )
        notes_parts: list[str] = []
        if rec["refused_lookups"]:
            notes_parts.append("refused: " + "; ".join(rec["refused_lookups"][:3]))
        if rec["error_line"]:
            notes_parts.append(rec["error_line"])
        notes = escape_md_cell(" | ".join(notes_parts)) if notes_parts else "-"
        lines.append(
            f"| {rank} | {escape_md_cell(name, 40)} | {cmake} | {result_label} | {stage} "
            f"| {seconds} | {escape_md_cell(pulled, 60)} | {escape_md_cell(shared, 60)} | {notes} |"
        )
    worked = sum(1 for rec in records if rec["works"])
    total = len(records)
    lines.append("")
    lines.append(f"{worked} of {total} work")
    return "\n".join(lines) + "\n"


def parse_shard(raw: str | None) -> tuple[int, int] | None:
    if raw is None:
        return None
    match = re.match(r"^\s*(\d+)\s*/\s*(\d+)\s*$", raw)
    if not match:
        raise RunnerError(f"--shard must be in I/N format (got {raw!r})")
    index = int(match.group(1))
    total = int(match.group(2))
    if total < 1 or index < 1 or index > total:
        raise RunnerError(f"--shard must satisfy 1 <= I <= N (got {raw!r})")
    return (index, total)


def shard_libraries(
    libs: list[dict[str, Any]],
    shard: tuple[int, int] | None,
) -> list[dict[str, Any]]:
    if shard is None:
        return libs
    index, total = shard
    return [lib for idx, lib in enumerate(libs) if idx % total == (index - 1)]


def discover_result_files(paths: list[Path]) -> list[Path]:
    found: list[Path] = []
    seen: set[Path] = set()
    for path in paths:
        if path.is_file():
            candidates = [path]
        elif path.is_dir():
            candidates = sorted(path.rglob("results.json"))
        else:
            raise RunnerError(f"merge input does not exist: {path}")
        for candidate in candidates:
            resolved = candidate.resolve()
            if resolved not in seen:
                seen.add(resolved)
                found.append(candidate)
    if not found:
        raise RunnerError("no results.json files found to merge")
    return found


def merge_result_files(paths: list[Path], out_dir: Path | None) -> dict[str, Any]:
    result_files = discover_result_files(paths)
    records: list[dict[str, Any]] = []
    seen_names: set[str] = set()
    mode: str | None = None
    dry_run: bool | None = None
    platform: str | None = None
    log_dirs: list[Path] = []

    for file_path in result_files:
        try:
            data = json.loads(file_path.read_text(encoding="utf-8"))
        except OSError as exc:
            raise RunnerError(f"cannot read {file_path}: {exc}") from exc
        except json.JSONDecodeError as exc:
            raise RunnerError(f"invalid JSON in {file_path}: {exc}") from exc

        if not isinstance(data, dict) or not isinstance(data.get("libraries"), list):
            raise RunnerError(f"{file_path} does not contain a top-level 'libraries' list")

        file_mode = data.get("mode")
        if isinstance(file_mode, str):
            if mode is None:
                mode = file_mode
            elif mode != file_mode:
                raise RunnerError(
                    f"conflicting corpus modes in merge inputs: {mode!r} vs {file_mode!r}"
                )
        if dry_run is None and isinstance(data.get("dry_run"), bool):
            dry_run = data["dry_run"]
        if platform is None and isinstance(data.get("platform"), str):
            platform = data["platform"]

        for rec in data["libraries"]:
            if not isinstance(rec, dict) or not isinstance(rec.get("name"), str):
                raise RunnerError(f"invalid library record in {file_path}")
            lib_name = rec["name"]
            if lib_name in seen_names:
                raise RunnerError(f"duplicate library {lib_name!r} across merge inputs")
            seen_names.add(lib_name)
            records.append(rec)

        shard_logs = file_path.parent / "logs"
        if shard_logs.is_dir():
            log_dirs.append(shard_logs)

    records.sort(key=lambda rec: (int(rec.get("rank", 0)), str(rec.get("name", ""))))
    payload: dict[str, Any] = {
        "mode": mode if mode is not None else "default",
        "dry_run": bool(dry_run) if dry_run is not None else False,
        "platform": platform if platform is not None else sys.platform,
        "total": len(records),
        "worked": sum(1 for rec in records if rec.get("works")),
        "libraries": records,
    }
    markdown = render_markdown_table(records)

    if out_dir is not None:
        try:
            out_dir.mkdir(parents=True, exist_ok=True)
            (out_dir / "results.json").write_text(
                json.dumps(payload, indent=2) + "\n", encoding="utf-8"
            )
            (out_dir / "results.md").write_text(markdown, encoding="utf-8")
            for shard_logs in log_dirs:
                dest_logs = out_dir / "logs"
                for log_file in sorted(shard_logs.iterdir()):
                    if log_file.is_file():
                        dest_logs.mkdir(parents=True, exist_ok=True)
                        shutil.copy2(log_file, dest_logs / log_file.name)
        except OSError as exc:
            raise RunnerError(f"failed to write merged results in {out_dir}: {exc}") from exc

    sys.stdout.write(markdown)
    return payload


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Run the mudskipper C/C++ library corpus measurement."
    )
    parser.add_argument(
        "--mud",
        type=str,
        default=None,
        help="Path to the mud binary (required unless --dry-run is set).",
    )
    parser.add_argument(
        "--top",
        type=int,
        default=50,
        help="Run ranks 1..N from corpus/libraries.toml (default: 50).",
    )
    parser.add_argument(
        "--only",
        action="append",
        default=[],
        help="Comma-separated library names to run (overrides --top).",
    )
    parser.add_argument(
        "--shard",
        type=str,
        default=None,
        help="Run shard I of N (1-based, e.g. 1/6) over the selected libraries.",
    )
    parser.add_argument(
        "--merge",
        nargs="+",
        type=Path,
        default=None,
        help="Merge shard results.json files (or directories containing them) and render the combined table.",
    )
    parser.add_argument(
        "--bare",
        action="store_true",
        help="No-recipe mode: stripped registry and git dependencies with no settings.",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="Output folder for results.json and results.md.",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Create scratch projects and print commands without invoking mud.",
    )
    parser.add_argument(
        "-j",
        "--jobs",
        type=int,
        default=None,
        help="Parallel build jobs passed to `mud build -j <n>`.",
    )
    parser.add_argument(
        "--timeout",
        type=int,
        default=1800,
        help="Per-command timeout in seconds (0 disables; default: 1800). A library's "
        "`timeout` in consumers.toml raises it for that library.",
    )
    parser.add_argument(
        "--corpus",
        type=Path,
        default=DEFAULT_CORPUS,
        help="Path to corpus/libraries.toml.",
    )
    parser.add_argument(
        "--consumers",
        type=Path,
        default=DEFAULT_CONSUMERS,
        help="Path to tests/corpus/consumers.toml.",
    )
    parser.add_argument(
        "--registry",
        type=Path,
        default=None,
        help="Path to registry/ folder (default: $MUD_REGISTRY or <repo>/registry).",
    )
    parser.add_argument(
        "--embedded-index",
        action="store_true",
        help="Use the index compiled into the mud binary instead of exporting MUD_REGISTRY.",
    )
    parser.add_argument(
        "--keep-tmp",
        action="store_true",
        help="Keep the temporary workspace after the run finishes.",
    )
    return parser.parse_args(argv)


def select_libraries(
    all_libs: list[dict[str, Any]],
    top: int,
    only_raw: list[str],
) -> list[dict[str, Any]]:
    if only_raw:
        requested: list[str] = []
        for item in only_raw:
            for part in item.split(","):
                name = part.strip()
                if name:
                    requested.append(name)
        if not requested:
            raise RunnerError("--only must name at least one library")
        known = {str(lib["name"]) for lib in all_libs}
        unknown = [name for name in requested if name not in known]
        if unknown:
            raise RunnerError(f"unknown library name(s) in --only: {', '.join(unknown)}")
        wanted = set(requested)
        return [lib for lib in all_libs if str(lib["name"]) in wanted]

    if top < 1:
        raise RunnerError("--top must be at least 1")
    return [lib for lib in all_libs if int(lib.get("rank", 0)) <= top]


def resolve_mud_binary(mud_arg: str | None, dry_run: bool) -> str:
    if not mud_arg:
        if dry_run:
            return str((REPO_ROOT / "build" / "mud").resolve())
        raise RunnerError("--mud <path> is required (unless --dry-run is set)")

    path = Path(mud_arg)
    if dry_run:
        return str(path.resolve() if not path.is_absolute() else path)

    if path.is_file() and os.access(path, os.X_OK):
        return str(path.resolve())
    found = shutil.which(mud_arg)
    if found:
        return found
    raise RunnerError(f"mud binary not found or not executable: {mud_arg}")


def resolve_registry_dir(registry_arg: Path | None) -> Path | None:
    if registry_arg is not None:
        if not registry_arg.is_dir():
            raise RunnerError(f"--registry is not a directory: {registry_arg}")
        return registry_arg.resolve()
    env_reg = os.environ.get("MUD_REGISTRY", "").strip()
    if env_reg:
        env_path = Path(env_reg)
        if not env_path.is_dir():
            raise RunnerError(f"MUD_REGISTRY is not a directory: {env_reg}")
        return env_path.resolve()
    if DEFAULT_REGISTRY.is_dir():
        return DEFAULT_REGISTRY.resolve()
    return None


def main(argv: list[str] | None = None) -> int:
    try:
        args = parse_args(sys.argv[1:] if argv is None else argv)
        if args.merge is not None:
            merge_result_files(args.merge, args.out)
            return 0
        if args.jobs is not None and args.jobs < 1:
            raise RunnerError("--jobs must be 1 or more")
        if args.timeout < 0:
            raise RunnerError("--timeout must be 0 or more")
        if args.embedded_index and args.registry is not None:
            raise RunnerError("--embedded-index cannot be combined with --registry")
        if args.embedded_index and args.bare:
            raise RunnerError("--embedded-index cannot be combined with --bare")

        shard = parse_shard(args.shard)
        mud_bin = resolve_mud_binary(args.mud, args.dry_run)
        all_libs = load_corpus(args.corpus)
        selected = shard_libraries(select_libraries(all_libs, args.top, args.only), shard)
        consumers_data = load_consumers(args.consumers)
        consumers_dir = args.consumers.parent / "consumers"
        if args.embedded_index:
            registry_dir = DEFAULT_REGISTRY.resolve() if DEFAULT_REGISTRY.is_dir() else None
        else:
            registry_dir = resolve_registry_dir(args.registry)
        index_packages = load_registry_index(registry_dir)

        if args.out is not None:
            try:
                args.out.mkdir(parents=True, exist_ok=True)
            except OSError as exc:
                raise RunnerError(f"cannot create --out directory {args.out}: {exc}") from exc

        tmp_root = Path(tempfile.mkdtemp(prefix="mud-corpus-"))
    except RunnerError as exc:
        sys.stderr.write(f"error: {exc}\n")
        return 1

    try:
        mud_home = tmp_root / "mud-home"
        projects_dir = tmp_root / "projects"
        mud_home.mkdir(parents=True, exist_ok=True)
        projects_dir.mkdir(parents=True, exist_ok=True)

        mud_env = os.environ.copy()
        mud_env["MUD_HOME"] = str(mud_home)
        mud_env["NO_COLOR"] = "1"

        bare_registry_dir: Path | None = None
        if args.bare:
            bare_registry_dir = tmp_root / "bare-registry"
            stripped_count = prepare_bare_registry(registry_dir, bare_registry_dir)
            mud_env["MUD_REGISTRY"] = str(bare_registry_dir)
            if registry_dir is None:
                sys.stderr.write(
                    "warning: registry/ directory not found; using empty bare registry\n"
                )
            elif args.dry_run:
                sys.stderr.write(
                    f"[dry-run] prepared bare registry ({stripped_count} entries) at {bare_registry_dir}\n"
                )
        elif args.embedded_index:
            mud_env.pop("MUD_REGISTRY", None)
        elif registry_dir is not None:
            mud_env["MUD_REGISTRY"] = str(registry_dir)

        if args.dry_run:
            sys.stderr.write(f"[dry-run] workspace: {tmp_root}\n")
            sys.stderr.write(f"[dry-run] MUD_HOME={mud_home}\n")
            if "MUD_REGISTRY" in mud_env:
                sys.stderr.write(f"[dry-run] MUD_REGISTRY={mud_env['MUD_REGISTRY']}\n")
            elif args.embedded_index:
                sys.stderr.write("[dry-run] MUD_REGISTRY=<unset: embedded index>\n")

        store_dir = mud_home / "store"
        build_dir = mud_home / "build"
        records: list[dict[str, Any]] = []

        for lib in selected:
            rank = int(lib["rank"])
            name = str(lib["name"])
            cmake_status = str(lib.get("cmake", "no"))

            base_record: dict[str, Any] = {
                "rank": rank,
                "name": name,
                "cmake": cmake_status,
                "mode": "bare" if args.bare else "default",
                "result": "skipped",
                "reason": None,
                "works": False,
                "failed_stage": None,
                "exit_code": None,
                "error_line": "",
                "error_lines": [],
                "refused_lookups": [],
                "seconds": 0.0,
                "stage_seconds": {},
                "pulled_packages": [],
                "tools_used": [],
                "system_paths": [],
                "non_platform_shared_libs": [],
                "entries": [],
                "commands": [],
            }

            # A library with no CMake build needs an index entry that says how to build it
            # (`sources` or `commands`); --bare strips that, so it cannot run there.
            if cmake_status == "no" and (args.bare or name not in index_packages):
                base_record["reason"] = "no_cmake" if args.bare else "no_index_entry"
                if args.dry_run:
                    sys.stderr.write(f"[dry-run] #{rank:02d} {name}: skipped ({base_record['reason']})\n")
                records.append(base_record)
                continue

            consumer = resolve_consumer_source(name, consumers_data, consumers_dir)
            if consumer is None:
                base_record["reason"] = "no_consumer"
                if args.dry_run:
                    sys.stderr.write(f"[dry-run] #{rank:02d} {name}: skipped (no consumer program)\n")
                records.append(base_record)
                continue

            source_relpath, source_content = consumer
            timeout = library_timeout(args.timeout, consumers_data.get(name))
            proj_dir = projects_dir / name
            create_scratch_project(proj_dir, source_relpath, source_content)

            init_cmd = [mud_bin, "init", "--name", safe_package_name(name)]
            add_cmd, dep_mode = build_add_command(
                mud_bin, lib, bare=args.bare, index_packages=index_packages
            )
            build_cmd = [mud_bin, "build"]
            if args.jobs is not None:
                build_cmd.extend(["-j", str(args.jobs)])
            run_cmd = [mud_bin, "run"]

            base_record["mode"] = dep_mode
            base_record["commands"] = [
                shlex.join(init_cmd),
                shlex.join(add_cmd),
                shlex.join(build_cmd),
                shlex.join(run_cmd),
            ]

            if args.dry_run:
                base_record["result"] = "dry_run"
                sys.stderr.write(f"[dry-run] #{rank:02d} {name} ({proj_dir}):\n")
                for cmd_str in base_record["commands"]:
                    sys.stderr.write(f"  {cmd_str}\n")
                records.append(base_record)
                continue

            sys.stderr.write(f"[{rank:02d}] {name} ({dep_mode})...\n")
            before_meta = snapshot_store_meta(store_dir)
            before_hooks = snapshot_hook_dirs(build_dir)

            total_start = time.monotonic()
            stage_seconds: dict[str, float] = {}
            all_stderr: list[str] = []
            run_stderr = ""
            failed_stage: str | None = None
            exit_code = 0
            error_line = ""
            error_lines: list[str] = []

            for stage_name, cmd in (
                ("init", init_cmd),
                ("add", add_cmd),
                ("build", build_cmd),
                ("run", run_cmd),
            ):
                stage_elapsed = 0.0
                attempt = 0
                while True:
                    rc, out, err, elapsed, timed_out = run_step(cmd, proj_dir, mud_env, timeout)
                    stage_elapsed += elapsed
                    if (
                        rc != 0
                        and not timed_out
                        and stage_name in ("add", "build")
                        and attempt < len(NETWORK_RETRY_DELAYS)
                        and is_transient_network_error(err, out)
                    ):
                        delay = NETWORK_RETRY_DELAYS[attempt]
                        attempt += 1
                        sys.stderr.write(
                            f"[{rank:02d}] {name} ({stage_name}): transient network error, "
                            f"retrying in {delay:.0f}s ({attempt}/{len(NETWORK_RETRY_DELAYS)})...\n"
                        )
                        time.sleep(delay)
                        continue
                    break

                stage_seconds[stage_name] = round(stage_elapsed, 3)
                if err:
                    all_stderr.append(err)
                if stage_name == "run":
                    run_stderr = err
                if rc != 0:
                    failed_stage = stage_name
                    exit_code = rc
                    error_line, error_lines = extract_error_lines(err, out)
                    if args.out is not None:
                        save_failure(args.out / "logs", name, stage_name, out, err, proj_dir)
                    break
                if stage_name == "init" and source_relpath == "src/main.c":
                    starter_cpp = proj_dir / "src" / "main.cpp"
                    if starter_cpp.exists():
                        starter_cpp.unlink()

            total_seconds = round(time.monotonic() - total_start, 3)
            lock_packages = parse_lockfile_packages(proj_dir / "mud.lock")
            (
                pulled_packages,
                tools_used,
                system_paths,
                opt_refusals,
                entry_records,
            ) = collect_store_facts(store_dir, before_meta, name, lock_packages)

            new_hooks = sorted(snapshot_hook_dirs(build_dir) - before_hooks)
            hook_refusals = inspect_hook_dirs_for_refusals(new_hooks)
            stderr_refusals = extract_refused_lookups_from_output("\n".join(all_stderr))
            refused_lookups = dedupe_preserve_order(
                stderr_refusals + hook_refusals + opt_refusals
            )

            platform_libraries = platform_libraries_of(mud_home)
            linked_libs: list[str] = []
            non_platform_shared: list[str] = []
            if failed_stage in (None, "run"):
                exe_path = find_built_executable(proj_dir, name, run_stderr)
                linked_libs = inspect_shared_libraries(exe_path)
                if sys.platform == "darwin":
                    non_platform_shared = linked_libs
                else:
                    non_platform_shared = [
                        lib
                        for lib in linked_libs
                        if not is_platform_library(lib, platform_libraries)
                    ]

            works = failed_stage is None
            base_record.update(
                {
                    "result": "pass" if works else "fail",
                    "works": works,
                    "failed_stage": failed_stage,
                    "exit_code": exit_code,
                    "error_line": error_line,
                    "error_lines": error_lines,
                    "refused_lookups": refused_lookups,
                    "seconds": total_seconds,
                    "stage_seconds": stage_seconds,
                    "pulled_packages": pulled_packages,
                    "tools_used": tools_used,
                    "system_paths": system_paths,
                    "linked_libs": linked_libs,
                    "non_platform_shared_libs": non_platform_shared,
                    "platform_libraries": platform_libraries,
                    "entries": entry_records,
                }
            )
            records.append(base_record)

        markdown = render_markdown_table(records)

        if args.out is not None:
            payload = {
                "mode": "bare" if args.bare else "default",
                "dry_run": args.dry_run,
                "platform": sys.platform,
                "total": len(records),
                "worked": sum(1 for rec in records if rec["works"]),
                "libraries": records,
            }
            if shard is not None:
                payload["shard"] = {"index": shard[0], "total": shard[1]}
            try:
                (args.out / "results.json").write_text(
                    json.dumps(payload, indent=2) + "\n", encoding="utf-8"
                )
                (args.out / "results.md").write_text(markdown, encoding="utf-8")
            except OSError as exc:
                sys.stderr.write(f"error: failed to write results in {args.out}: {exc}\n")
                return 1

        sys.stdout.write(markdown)
        return 0
    finally:
        if args.keep_tmp:
            sys.stderr.write(f"kept temporary workspace: {tmp_root}\n")
        else:
            shutil.rmtree(tmp_root, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
