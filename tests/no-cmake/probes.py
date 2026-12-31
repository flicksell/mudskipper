"""Tiny projects, each with one thing that only some systems have. Prints what `mud` does with it."""
import os, pathlib, platform, shutil, subprocess, sys

MUD = str(pathlib.Path("build/mud.exe" if os.name == "nt" else "build/mud").resolve())
ROOT = pathlib.Path(os.environ.get("WORK", "work")).resolve() / "probes"
HEAD = '[package]\nname = "a"\nversion = "1.2.3"\n'
MODULES = '''target_sources(a PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${MUD_PROJECT_DIR}/src" FILES "${MUD_PROJECT_DIR}/src/m.cppm")
set_target_properties(a bin_a PROPERTIES CXX_SCAN_FOR_MODULES ON)
'''
Q = {"src/window.h": '#include <QWidget>\nclass Window : public QWidget {\n  Q_OBJECT\npublic: int n = 0;\npublic slots: void hit() { ++n; }\nsignals: void go(); };\n',
     "src/main.cpp": '#include "window.h"\n#include "ui_form.h"\n#include <QApplication>\n#include <QFile>\nint main(int c, char** v) { qputenv("QT_QPA_PLATFORM", "offscreen"); QApplication a(c, v); Window w; Ui::Form f; f.setupUi(&w);\n'
                     'QObject::connect(&w, &Window::go, &w, &Window::hit); emit w.go(); return w.n == 1 && QFile::exists(":/x.txt") ? 0 : 1; }\n',
     "src/window.cpp": '#include "window.h"\n', "x.txt": "x\n",
     "res.qrc": '<RCC><qresource prefix="/"><file>x.txt</file></qresource></RCC>\n',
     "src/form.ui": '<?xml version="1.0"?><ui version="4.0"><class>Form</class><widget class="QWidget" name="Form"/></ui>\n'}
PROBES = {
    "modules": ({"src/m.cppm": "export module m;\nexport int f() { return 0; }\n", "src/l.cpp": "int l() { return 1; }\n",
                 "src/main.cpp": "import m;\nint main() { return f(); }\n"}, MODULES, None),
    "modules-with-no-script": ({"src/m.cppm": "export module m;\nexport int f() { return 0; }\n", "src/l.cpp": "int l() { return 1; }\n",
                                "src/main.cpp": "import m;\nint main() { return f(); }\n"}, "", None),
    "fortran": ({"src/main.cpp": 'extern "C" void f_(int*);\nint main() { int n = 0; f_(&n); return n - 7; }\n',
                 "src/f.f90": "subroutine f(n)\n integer :: n\n n = 7\nend subroutine\n"},
                'enable_language(Fortran)\ntarget_sources(bin_a PRIVATE "${MUD_PROJECT_DIR}/src/f.f90")\n', "Linux"),
    "windows": ({"src/main.cpp": '#include <windows.h>\nextern "C" int seven();\nint WINAPI WinMain(HINSTANCE h, HINSTANCE, LPSTR, int) { return FindResourceA(h, MAKEINTRESOURCEA(1), RT_VERSION) && seven() == 7 ? 0 : 1; }\n',
                 "src/a.rc": '#include <winver.h>\n1 VERSIONINFO\nFILEVERSION 1,2,3,0\nBEGIN\nEND\n',
                 "src/a.manifest": '<?xml version="1.0"?><assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0"><asmv3:application xmlns:asmv3="urn:schemas-microsoft-com:asm.v3"><asmv3:windowsSettings><activeCodePage xmlns="http://schemas.microsoft.com/SMI/2019/WindowsSettings">UTF-8</activeCodePage></asmv3:windowsSettings></asmv3:application></assembly>\n',
                 "src/s.asm": ".code\nseven proc\n mov eax, 7\n ret\nseven endp\nend\n"},
                'enable_language(ASM_MASM)\ntarget_sources(bin_a PRIVATE "${MUD_PROJECT_DIR}/src/a.rc" "${MUD_PROJECT_DIR}/src/a.manifest" "${MUD_PROJECT_DIR}/src/s.asm")\n'
                'set_target_properties(bin_a PROPERTIES WIN32_EXECUTABLE ON)\n', "Windows"),
    "utf8-output": ({"src/main.cpp": "int main() {}\n", "tests/t.cpp": "int main() {}\n"}, "find_package(OpenMP)\nfind_package(X11)\nmessage(STATUS \"openmp ${OpenMP_CXX_FOUND} x11 ${X11_FOUND}\")\n", None),
    "qt": (Q, 'find_package(Qt6 REQUIRED COMPONENTS Widgets)\nset_target_properties(bin_a PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON)\n'
              'target_sources(bin_a PRIVATE "${MUD_PROJECT_DIR}/res.qrc" "${MUD_PROJECT_DIR}/src/window.h")\n', "qt"),
    "qt-ui-listed": (Q, 'find_package(Qt6 REQUIRED COMPONENTS Widgets)\nset_target_properties(bin_a PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON)\n'
              'target_sources(bin_a PRIVATE "${MUD_PROJECT_DIR}/res.qrc" "${MUD_PROJECT_DIR}/src/window.h" "${MUD_PROJECT_DIR}/src/form.ui")\n', "qt"),
    "qt-all-targets": (Q, 'find_package(Qt6 REQUIRED COMPONENTS Widgets)\nset_target_properties(${MUD_TARGETS} PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON)\n'
              'target_sources(bin_a PRIVATE "${MUD_PROJECT_DIR}/res.qrc" "${MUD_PROJECT_DIR}/src/window.h" "${MUD_PROJECT_DIR}/src/form.ui")\n', "qt"),
}
want = sys.argv[1:]
for name, (files, script, system) in PROBES.items():
    if want and name not in want or not want and system not in (None, platform.system()):
        continue
    p = ROOT / name
    for f, text in files.items():
        (p / f).parent.mkdir(parents=True, exist_ok=True)
        (p / f).write_text(text)
    (p / "mud.toml").write_text(HEAD + ('\n[dependencies]\nqt = { version = "6", targets = ["Qt6::Widgets"] }\n' if name.startswith("qt") else ""))
    if script:
        (p / "build.cmake").write_text(script)
    env = dict(os.environ)
    if name.startswith("modules") and platform.system() == "Linux" and shutil.which("g++-14"):
        env.update(CC="gcc-14", CXX="g++-14")
    r = subprocess.run([MUD, "run"], cwd=p, env=env, capture_output=True, text=True, encoding="utf8", errors="replace")
    print(f"##### {name}: mud run exits with {r.returncode}\n" + "\n".join((r.stdout + r.stderr).splitlines()[-25:]), flush=True)
