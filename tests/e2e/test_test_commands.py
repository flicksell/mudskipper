"""How a test is run: `args`, `folder`, `script`, a pattern in `main`, and the library in it
(docs/contracts/manifest.md, "Tests")."""

import os
import shutil
import sys
from pathlib import Path

from mudtest import MudTestCase

PACKAGE = '[package]\nname = "{}"\nversion = "0.1.0"\n'
PYTHON = Path(sys.executable)


class Commands(MudTestCase):
    def env(self):
        """With the Python that runs this on the PATH, under the name that `script` has."""
        env = super().env()
        env["PATH"] = str(PYTHON.parent) + os.pathsep + env.get("PATH", "")
        return env

    def test_arguments_a_folder_and_a_script(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + f"""
[[test]]
name = "words"
main = "tests/words.cpp"
args = ["a b", "c;d", "{{\\"x\\": 1}}", "", "{{bin.app}}"]
folder = "tests/data"

[[test]]
name = "spec"
script = ["{PYTHON.name}", "tests/spec.py", "--program", "{{bin.app}} --loud"]

[[test]]
name = "itself"
script = ["{{bin.app}}", "ok"]
""",
            "src/main.cpp": "#include <cstdio>\nint main(int count, char** words) {\n"
                            "  if (count > 1) std::puts(words[1]);\n  return count != 2;\n}\n",
            "tests/words.cpp": """#include <cstdio>
#include <cstring>
int main(int count, char** words) {
  const char* expected[] = {"a b", "c;d", "{\\"x\\": 1}", ""};
  if (count != 6) return 1;
  for (int i = 0; i < 4; ++i) if (std::strcmp(words[i + 1], expected[i])) return 2 + i;
  std::FILE* program = std::fopen(words[5], "rb");
  std::FILE* here = std::fopen("here.txt", "r");
  return program && here ? 0 : 9;
}
""",
            "tests/data/here.txt": "x\n",
            "tests/spec.py": "import subprocess, sys\n"
                             "program, flag = sys.argv[2].rsplit(' ', 1)\n"
                             "sys.exit(subprocess.run([program, flag], capture_output=True, text=True)"
                             ".stdout != '--loud\\n')\n"})
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("Testing 3 tests\n", res.err)
        res = self.mud("test", "spec", cwd=proj)
        self.assertOk(res)
        self.assertIn("Testing 1 test\n", res.err)

        (proj / "tests/spec.py").write_text("print('WRONG'); raise SystemExit(3)\n", encoding="utf-8")
        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("WRONG", res.out)

    def test_a_script_leaves_the_tests_of_the_folder(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") +
            '\n[[test]]\nname = "version"\nscript = ["{bin.app}"]\n',
            "src/main.cpp": "int main() {}\n", "tests/unit.cpp": "int main() {}\n"})
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("Testing 2 tests\n", res.err)

    def test_what_is_wrong_with_one(self):
        files = {"src/main.cpp": "int main() {}\n"}
        for table, message in (
                ('script = ["{bin.gone}"]', "names a program that the project does not have: `{bin.gone}`"),
                ('script = ["tests/gone.sh"]', "starts with a file that does not exist: `tests/gone.sh`"),
                ('script = ["{bin.app}"]\nfolder = "gone"', "names a folder that does not exist: `gone`")):
            with self.subTest(table):
                proj = self.make_project("wrong", {
                    "mud.toml": PACKAGE.format("app") + f'\n[[test]]\nname = "t"\n{table}\n', **files})
                res = self.mud("test", cwd=proj)
                self.assertExit(res, 2)
                self.assertErrorFormat(res, require_help=True)
                self.assertIn(message, res.err)

    def test_a_script_at_the_top_and_a_program_that_is_not_there(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[[test]]\nname = "top"\nscript = ["./check.sh"]\n',
            "src/main.cpp": "int main() {}\n", "check.sh": "#!/bin/sh\nexit 0\n"})
        (proj / "check.sh").chmod(0o755)
        if os.name != "nt":  # which starts no such file
            self.assertOk(self.mud("test", cwd=proj))
        manifest = (proj / "mud.toml").read_text(encoding="utf-8")
        (proj / "mud.toml").write_text(manifest.replace("./check.sh", "chekc.sh") +
                                       '\n[[test]]\nname = "app"\nscript = ["{bin.app}"]\n', encoding="utf-8")
        res = self.mud("test", cwd=proj)
        self.assertExit(res, 1)
        self.assertErrorFormat(res, require_help=True)
        self.assertEqual(res.err.count("error: "), 1)
        self.assertIn("test `top` starts with `chekc.sh`, and there is no such program on your PATH", res.err)
        self.assertNotIn("PATH", self.mud("test", "app", cwd=proj).err)

    def test_python3_is_the_machines_python(self):
        """On Windows nothing is called so, but for a stand-in that opens the Microsoft Store."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[[test]]\nname = "spec"\nscript = ["python3", "tests/spec.py"]\n',
            "src/main.cpp": "int main() {}\n", "tests/spec.py": "print('checked')\n"})
        env = self.env()
        if os.name == "nt":
            apps = self.tmp / "WindowsApps"
            apps.mkdir()
            shutil.copy2(shutil.which("where"), apps / "python3.exe")  # a program that fails here
            env["PATH"] = str(apps) + os.pathsep + env["PATH"]
        self.assertOk(self.mud("test", cwd=proj, env=env))

    def test_verbose_shows_what_a_test_prints(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[[test]]\nname = "says"\nscript = ["{bin.app}", "a word"]\n',
            "src/main.cpp": "#include <cstdio>\nint main(int, char** words) { std::printf(\"said %s\\n\", words[1]); }\n"})
        self.assertNotIn("said a word", self.mud("test", cwd=proj).out)
        self.assertIn("said a word", self.mud("test", "-v", cwd=proj).out)

    def test_a_file_of_a_pattern_without_a_main(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + '\n[[bin]]\nmain = "tools/*.cpp"\n',
            "tools/one.cpp": "int main() {}\n", "tools/helper.cpp": "int help() { return 1; }\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 1)
        self.assertIn("`helper` has no main(): every file that `tools/*.cpp` matches is a program of its own; move "
                      "`tools/helper.cpp` to a folder that it does not match, if several of them share it", res.err)

    def test_in_a_workspace(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["one", "two"]\n',
            "one/mud.toml": PACKAGE.format("one") +
            '\n[[test]]\nname = "here"\nscript = ["{bin.one}"]\nfolder = "data"\n',
            "one/data/x.txt": "x\n",
            "one/src/main.cpp": "#include <cstdio>\nint main() { return !std::fopen(\"x.txt\", \"r\"); }\n",
            "two/mud.toml": PACKAGE.format("two"), "two/src/main.cpp": "int main() {}\n"})
        res = self.mud("test", cwd=root)
        self.assertOk(res)
        self.assertIn("Testing 1 test\n", res.err)
        self.assertOk(self.mud("test", "here", "-p", "one", cwd=root))


class TheLibraryInATest(MudTestCase):
    def test_what_registers_itself_is_there(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"),
            "src/parts.hpp": "int& parts();\n",
            "src/parts.cpp": '#include "parts.hpp"\nint& parts() { static int count; return count; }\n',
            "src/sound.cpp": '#include "parts.hpp"\nstatic int here = ++parts();\n',
            "tests/parts.cpp": '#include "parts.hpp"\nint main() { return parts() != 1; }\n'})
        self.assertOk(self.mud("test", cwd=proj))

    def test_one_that_includes_a_source_of_the_library(self):
        """To test what the source keeps to itself. Each symbol was there twice."""
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"),
            "src/parse.cpp": "static int digit(char c) { return c - '0'; }\n"
                             "int parse(const char* text) { return digit(*text); }\n",
            "src/print.cpp": "int print() { return 5; }\n",
            "tests/inside.cpp": '#include "../src/parse.cpp"\nint print();\n'
                                "int main() { return digit('3') + print() - 8; }\n",
            "tests/outside.cpp": "int parse(const char*);\nint main() { return parse(\"0\"); }\n"})
        self.assertOk(self.mud("test", cwd=proj))


class Ports(MudTestCase):
    """The shape of real projects whose build.cmake had these lines
    (docs/notes/templates-tests-includes.md), now without one."""

    def test_cjson(self):
        """Six lines of build.cmake, and a table for each of twenty-one tests."""
        proj = self.make_project("cjson", {
            "mud.toml": PACKAGE.format("cjson") + """
[lib]
sources = ["cJSON.c", "cJSON_Utils.c"]
include = ["."]

[[test]]
main = "tests/*.c"
sources = ["tests/unity/src/unity.c", "tests/unity_setup.c"]
include = ["tests/unity/src"]
folder = "tests"
""",
            "cJSON.h": "int cJSON_Parse(void);\n", "cJSON_Utils.h": "int cJSONUtils_Get(void);\n",
            "cJSON.c": '#include "cJSON.h"\nstatic int parse_number(void) { return 1; }\n'
                       "int cJSON_Parse(void) { return parse_number(); }\n",
            "cJSON_Utils.c": '#include "cJSON.h"\n#include "cJSON_Utils.h"\n'
                             "int cJSONUtils_Get(void) { return cJSON_Parse(); }\n",
            "tests/common.h": '#include "../cJSON.c"\n',
            "tests/unity/src/unity.h": "int unity(void);\n",
            "tests/unity/src/unity.c": "int unity(void) { return 0; }\n",
            "tests/unity_setup.c": "int setup_here;\n",
            "tests/inputs/one": "x\n",
            "tests/parse_number.c": '#include "unity.h"\n#include "common.h"\n#include <stdio.h>\n'
                                    "int main(void) {\n  return fopen(\"inputs/one\", \"r\") && "
                                    "parse_number() == 1 ? unity() : 1;\n}\n",
            "tests/utils_tests.c": '#include "unity.h"\n#include "common.h"\n#include "../cJSON_Utils.h"\n'
                                   "int main(void) { return cJSONUtils_Get() == 1 ? unity() : 1; }\n"})
        res = self.mud("test", cwd=proj)
        self.assertOk(res)
        self.assertIn("Testing 2 tests\n", res.err)

    def test_llama(self):
        """One program that several tests start, each with a file of its own."""
        proj = self.make_project("llama", {
            "mud.toml": PACKAGE.format("llama") + """
[[bin]]
name = "test-tokenizer-0"
main = "tests/test-tokenizer-0.cpp"

[[test]]
name = "test-tokenizer-0-falcon"
script = ["{bin.test-tokenizer-0}", "models/falcon.gguf"]

[[test]]
name = "test-tokenizer-0-phi"
script = ["{bin.test-tokenizer-0}", "models/phi.gguf"]
""",
            "models/falcon.gguf": "x\n", "models/phi.gguf": "x\n",
            "tests/test-tokenizer-0.cpp": "#include <cstdio>\nint main(int count, char** words) {\n"
                                          "  return count != 2 || !std::fopen(words[1], \"r\");\n}\n"})
        # The file in tests/ is a program of its own table, and no test besides.
        res = self.mud("test", "test-tokenizer-0-falcon", "test-tokenizer-0-phi", cwd=proj)
        self.assertOk(res)
        self.assertIn("Testing 2 tests\n", res.err)
