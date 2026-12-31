"""What a command shows in a console window of Windows, as its user sees it: run by this file, as a
program, in a new console of its own, whose screen is read when the command has ended.

A pipe would hide what only a console does: the code page it shows bytes in, the escape sequences
it does not take, the lines that are written over, and Ctrl-C."""

import ctypes
import glob
import json
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path

COLUMNS, ROWS = 1000, 6000  # no line is wrapped, and little scrolls away
WINDOW = 120  # what a program is told is visible


class SmallScreen(RuntimeError):
    """A console whose screen cannot be made large enough to keep what a command shows."""


class Shown:
    def __init__(self, code, text, seconds, timed_out):
        self.code = code
        self.text = text
        self.seconds = seconds
        self.timed_out = timed_out

    def __repr__(self):
        return f"exit {self.code}{', stopped: it took too long' if self.timed_out else ''}\n{self.text}"


class Screen:
    """A command started in a console of its own; `wait()` gives what it showed."""

    def __init__(self, command, cwd=None, env=None, timeout=600, interrupt_at=None):
        """`command`: a list, or a command line as Windows takes it. `interrupt_at`: a pattern of
        paths; Ctrl-C is pressed a second after one of them exists."""
        self.folder = tempfile.TemporaryDirectory(prefix="screen-")
        self.told = Path(self.folder.name) / "command.json"
        self.answer = Path(self.folder.name) / "shown.json"
        self.timeout = timeout
        self.told.write_text(json.dumps({
            "command": command, "cwd": str(cwd) if cwd else None, "env": env, "timeout": timeout,
            "interrupt_at": interrupt_at,
        }), encoding="utf-8")
        # By its name, the console that Windows has always had. A new console is otherwise the terminal
        # chosen on the machine, and Windows Terminal, which Windows Server 2025 chooses, keeps no
        # more than its window shows: the start of a longer output would be gone.
        system = os.path.join(os.environ.get("SystemRoot", "C:\\Windows"), "System32", "conhost.exe")
        self.process = subprocess.Popen(
            [system, sys.executable, "-I", __file__, str(self.told), str(self.answer)])

    def wait(self):
        try:
            self.process.wait(self.timeout + 60)
            if not self.answer.exists():
                raise RuntimeError(f"no screen could be read (exit {self.process.returncode})")
            answer = json.loads(self.answer.read_text(encoding="utf-8"))
            if "error" in answer:
                raise SmallScreen(answer["error"])
            return Shown(**answer)
        finally:
            self.folder.cleanup()


def show(command, **given):
    return Screen(command, **given).wait()


# ---------------------------------------------------------------- in the new console


class _Coord(ctypes.Structure):
    _fields_ = [("x", ctypes.c_short), ("y", ctypes.c_short)]


class _Rect(ctypes.Structure):
    _fields_ = [(name, ctypes.c_short) for name in ("left", "top", "right", "bottom")]


class _Info(ctypes.Structure):
    _fields_ = [("size", _Coord), ("cursor", _Coord), ("attributes", ctypes.c_ushort),
                ("window", _Rect), ("largest", _Coord)]


def _kernel():
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.restype = ctypes.c_void_p
    kernel.CreateFileW.argtypes = [ctypes.c_wchar_p, ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p,
                                   ctypes.c_uint32, ctypes.c_uint32, ctypes.c_void_p]
    kernel.SetConsoleScreenBufferSize.argtypes = [ctypes.c_void_p, _Coord]
    kernel.SetConsoleWindowInfo.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(_Rect)]
    kernel.GetConsoleScreenBufferInfo.argtypes = [ctypes.c_void_p, ctypes.POINTER(_Info)]
    kernel.ReadConsoleOutputCharacterW.argtypes = [ctypes.c_void_p, ctypes.c_wchar_p, ctypes.c_uint32,
                                                   _Coord, ctypes.POINTER(ctypes.c_uint32)]
    kernel.SetConsoleCtrlHandler.argtypes = [ctypes.c_void_p, ctypes.c_int]
    return kernel


def _open_screen(kernel):
    read_write, share, existing = 0xC0000000, 3, 3
    return kernel.CreateFileW("CONOUT$", read_write, share, None, existing, 0, None)


def _read(kernel):
    screen = _open_screen(kernel)
    info = _Info()
    if not kernel.GetConsoleScreenBufferInfo(screen, ctypes.byref(info)):
        raise ctypes.WinError(ctypes.get_last_error())
    lines = []
    for y in range(info.cursor.y + 1):
        buffer = ctypes.create_unicode_buffer(info.size.x + 1)
        count = ctypes.c_uint32()
        kernel.ReadConsoleOutputCharacterW(screen, buffer, info.size.x, _Coord(0, y), ctypes.byref(count))
        lines.append(buffer[:count.value].rstrip())
    return "\n".join(lines).rstrip("\n") + "\n"


def _in_new_console(told, answer):
    kernel = _kernel()
    # Ctrl-C reaches the programs started here, whatever started this one says of itself.
    kernel.SetConsoleCtrlHandler(None, 0)
    kept = ctypes.WINFUNCTYPE(ctypes.c_int, ctypes.c_uint32)(lambda event: 1)
    kernel.SetConsoleCtrlHandler(ctypes.cast(kept, ctypes.c_void_p), 1)
    screen = _open_screen(kernel)
    kernel.SetConsoleScreenBufferSize(screen, _Coord(COLUMNS, ROWS))
    kernel.SetConsoleWindowInfo(screen, 1, ctypes.byref(_Rect(0, 0, WINDOW - 1, 29)))
    info = _Info()
    kernel.GetConsoleScreenBufferInfo(screen, ctypes.byref(info))
    if info.size.x < COLUMNS or info.size.y < ROWS:
        _answer(answer, {"error": f"the console's screen stays at {info.size.x} x {info.size.y}: "
                                  "it would lose the start of what a command shows"})
        return

    start = time.monotonic()
    process = subprocess.Popen(told["command"], cwd=told["cwd"], env=told["env"])
    pressed = None
    timed_out = False
    while process.poll() is None:
        now = time.monotonic()
        if told["interrupt_at"] and pressed is None and glob.glob(told["interrupt_at"], recursive=True):
            pressed = now + 1
        if pressed and now >= pressed:
            kernel.GenerateConsoleCtrlEvent(0, 0)
            pressed = float("inf")
        if now - start > told["timeout"]:
            timed_out = True
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], capture_output=True)
            process.wait(30)
        time.sleep(0.02)
    seconds = time.monotonic() - start
    _answer(answer, {"code": process.returncode, "text": _read(kernel), "seconds": round(seconds, 2),
                     "timed_out": timed_out})


def _answer(file, what):
    partial = Path(str(file) + ".part")
    partial.write_text(json.dumps(what), encoding="utf-8")
    os.replace(partial, file)


if __name__ == "__main__":
    _in_new_console(json.loads(Path(sys.argv[1]).read_text(encoding="utf-8")), Path(sys.argv[2]))
