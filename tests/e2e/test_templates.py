"""Files that mud fills in: `src/version.h.in` (docs/contracts/manifest.md, "Files to fill in")."""

import shutil

from mudtest import MudTestCase

PACKAGE = '[package]\nname = "{}"\nversion = "1.2.3-beta.1"\n'
SAY = "#include <cstdio>\n"


class Templates(MudTestCase):
    def test_the_version_in_a_header_and_a_source(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app") + "\n[cmake]\noptions = { CHANNEL = \"nightly\" }\n",
            "include/app/version.h.in":
                "#define VERSION \"@PROJECT_VERSION@ @App_VERSION_MAJOR@ @MUD_PACKAGE_VERSION@\"\n",
            "src/net/limits.hpp.in": "#define CHANNEL \"@CHANNEL@\" // mail me@example.com\n",
            "src/name.cpp.in": "const char* name() { return \"${PROJECT_NAME}\"; }\n",
            # Of another tool: no name of CMake's in it.
            "src/Makefile.in": "@PREFIX@\n", "src/old.h.in": "#undef HAVE_POLL\n",
            "src/net/channel.cpp": '#include "limits.hpp"\nconst char* channel() { return CHANNEL; }\n',
            "src/main.cpp": SAY + "#include <app/version.h>\n"
                            "const char* name();\nconst char* channel();\n"
                            'int main() { std::printf("%s %s %s\\n", VERSION, name(), channel()); }\n'})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "1.2.3 1 1.2.3-beta.1 app nightly\n")
        self.assertFalse((proj / "include/app/version.h").exists())
        # Another version, and another text.
        manifest = proj / "mud.toml"
        manifest.write_text(manifest.read_text(encoding="utf-8").replace("1.2.3-beta.1", "2.0.0"),
                            encoding="utf-8")
        (proj / "src/name.cpp.in").write_text(
            "const char* name() { return \"@PROJECT_NAME@!\"; }\n", encoding="utf-8")
        self.assertEqual(self.mud("run", cwd=proj).out, "2.0.0 2 2.0.0 app! nightly\n")

    def test_a_template_that_is_gone_leaves_nothing(self):
        """The build found what it had made before, and went wrong only on another machine."""
        for commit in ("", " @GIT_COMMIT@"):
            with self.subTest(commit):
                proj = self.make_project("gone", {
                    "mud.toml": PACKAGE.format("app"),
                    "src/net/version.h.in": f"#define VERSION \"@PROJECT_VERSION@{commit}\"\n",
                    "src/net/name.cpp.in": "const char* name() { return \"@PROJECT_NAME@\"; }\n",
                    "src/net/net.cpp": '#include "version.h"\nconst char* version() { return VERSION; }\n',
                    "src/main.cpp": SAY + "const char* name();\nint main() { std::puts(name()); }\n"})
                self.assertEqual(self.mud("run", cwd=proj).out, "app\n")
                (proj / "src/net/version.h.in").rename(proj / "src/net/about.h.in")
                res = self.mud("build", cwd=proj)
                self.assertExit(res, 1)
                self.assertIn("version.h", res.out + res.err)
                (proj / "src/net/net.cpp").write_text('#include "about.h"\nconst char* version() { return VERSION; }\n',
                                                      encoding="utf-8")
                self.assertEqual(self.mud("run", cwd=proj).out, "app\n")
                self.assertNotIn("Building", self.mud("build", cwd=proj).err)
                self.assertEqual(sorted(path.name for path in (proj / ".mud/build/dev/filled").rglob("*.h")), ["about.h"])
                shutil.rmtree(proj)

    def test_what_cannot_be_filled_in_and_what_build_cmake_fills_in(self):
        proj = self.make_project("app", {
            "mud.toml": PACKAGE.format("app"),
            "src/config.h.in": "#cmakedefine HAVE_STDIO\n#define VERSION \"@PROJECT_VERSION@\"\n",
            "src/main.cpp": SAY + "#include \"config.h\"\n#ifndef HAVE_STDIO\n#error no check\n#endif\n"
                            "int main() { std::puts(VERSION); }\n"})
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertErrorFormat(res, require_help=True)
        self.assertIn("`src/config.h.in` has `#cmakedefine`, which mud does not fill in", res.err)
        self.assertIn("build.cmake", res.err)
        (proj / "build.cmake").write_text(
            "include(CheckIncludeFileCXX)\ncheck_include_file_cxx(stdio.h HAVE_STDIO)\n"
            'configure_file("${MUD_PROJECT_DIR}/src/config.h.in" "${CMAKE_CURRENT_BINARY_DIR}/gen/config.h")\n'
            'target_include_directories(bin_app PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/gen")\n',
            encoding="utf-8")
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "1.2.3\n")

        (proj / "build.cmake").unlink()
        (proj / "src/config.h.in").write_text("#define VERSION \"@WHO@\"\n", encoding="utf-8")
        res = self.mud("build", cwd=proj)
        self.assertExit(res, 2)
        self.assertIn("`src/config.h.in` has `@WHO@`, and nothing gives it a value", res.err)
        # One that is there already is the project's own.
        (proj / "src/config.h").write_text("#define HAVE_STDIO\n#define VERSION \"own\"\n",
                                           encoding="utf-8")
        self.assertEqual(self.mud("run", cwd=proj).out, "own\n")


class Commit(MudTestCase):
    FILES = {
        "mud.toml": PACKAGE.format("app"),
        "src/version.h.in": "#define COMMIT \"@GIT_COMMIT@\"\n",
        "src/main.cpp": SAY + "#include \"version.h\"\nint main() { std::puts(COMMIT); }\n"}

    def commit(self, proj, *more):
        self._git(proj, "commit", "-q", "--allow-empty", "-m", "x", *more)
        return self._git(proj, "rev-parse", "HEAD").strip()

    def test_it_is_looked_up_in_each_build(self):
        proj = self.make_project("app", self.FILES)
        self.assertEqual(self.mud("run", cwd=proj).out, "unknown\n")
        self._git(proj, "init", "-q", "-b", "main")
        first = self.commit(proj)
        res = self.mud("run", cwd=proj)
        self.assertEqual(res.out, first + "\n")
        self.assertNotIn("Configuring", res.err)
        # Nothing is run, and nothing said, while it is the same.
        res = self.mud("build", cwd=proj)
        self.assertOk(res)
        self.assertNotIn("Building", res.err, msg=repr(res))

        second = self.commit(proj)
        self.assertNotEqual(first, second)
        res = self.mud("run", cwd=proj)
        self.assertEqual(res.out, second + "\n")
        self.assertNotIn("Configuring", res.err)
        # With its branches packed into one file, and with none at hand.
        self._git(proj, "gc", "-q")
        self.assertEqual(self.mud("run", cwd=proj).out, second + "\n")
        third = self.commit(proj)
        self.assertEqual(self.mud("run", cwd=proj).out, third + "\n")
        self._git(proj, "checkout", "-q", "--detach", first)
        self.assertEqual(self.mud("run", cwd=proj).out, first + "\n")

    def test_a_worktree_and_a_member_of_a_workspace(self):
        root = self.make_project("space", {
            "mud.toml": '[workspace]\nmembers = ["app"]\n',
            **{"app/" + name: text for name, text in self.FILES.items()}})
        self._git(root, "init", "-q", "-b", "main")
        self._git(root, "add", ".")
        first = self.commit(root)
        tree = self.tmp / "a tree"
        self._git(root, "worktree", "add", "-q", "-b", "other/name", str(tree))
        second = self.commit(tree)
        self.assertEqual(self.mud("run", "-p", "app", cwd=root).out, first + "\n")
        self.assertEqual(self.mud("run", "-p", "app", cwd=tree).out, second + "\n")


class Library(MudTestCase):
    def library(self):
        return self.make_project("lib", {
            "mud.toml": PACKAGE.format("lib"),
            "include/lib/version.h.in":
                "#define LIB \"@PROJECT_VERSION@ @GIT_COMMIT@\"\nconst char* lib();\n",
            "src/lib.cpp": "#include \"lib/version.h\"\nconst char* lib() { return LIB; }\n"})

    def test_for_another_project(self):
        lib = self.library()
        self._git(lib, "init", "-q", "-b", "main")
        self._git(lib, "add", ".")
        self._git(lib, "commit", "-q", "-m", "x")
        for source in ('path = "../lib"', f'git = "{lib.as_uri()}"'):
            user = self.make_project("user" + source[:3], {
                "mud.toml": PACKAGE.format("user") + f"\n[dependencies]\nlib = {{ {source} }}\n",
                "src/main.cpp": SAY + "#include <lib/version.h>\n"
                                'int main() { std::printf("%s|%s\\n", LIB, lib()); }\n'})
            res = self.mud("run", cwd=user)
            self.assertOk(res)
            self.assertEqual(res.out, "1.2.3 unknown|1.2.3 unknown\n")

    def test_installed(self):
        lib = self.library()
        out = self.tmp / "out"
        res = self.mud("install", "--prefix", str(out), cwd=lib)
        self.assertOk(res)
        self.assertNotIn("warning", res.err)
        self.assertIn("1.2.3 unknown", (out / "include/lib/version.h").read_text(encoding="utf-8"))
        self.assertFalse((out / "include/lib/version.h.in").exists())


class Ports(MudTestCase):
    """The shape of real projects whose build.cmake filled these in
    (docs/notes/templates-tests-includes.md), now without one."""

    def test_btop(self):
        """Seven lines: the commit and the compiler. Two names of its own became CMake's."""
        proj = self.make_project("btop", {
            "mud.toml": PACKAGE.format("btop") + "\n[cmake]\noptions = { CONFIGURE_COMMAND = \"mud build\" }\n",
            "src/config.h.in": "#pragma once\n#include <string_view>\n"
                               "constexpr std::string_view GIT_COMMIT = \"@GIT_COMMIT@\";\n"
                               "constexpr std::string_view COMPILER = \"@CMAKE_CXX_COMPILER_ID@\";\n"
                               "constexpr std::string_view CONFIGURE_COMMAND = \"@CONFIGURE_COMMAND@\";\n",
            "src/main.cpp": SAY + "#include \"config.h\"\n"
                            "int main() { std::puts(GIT_COMMIT.data()); std::puts(CONFIGURE_COMMAND.data());\n"
                            "  return COMPILER.empty(); }\n"})
        res = self.mud("run", cwd=proj)
        self.assertOk(res)
        self.assertEqual(res.out, "unknown\nmud build\n")

    def test_fineftp(self):
        """Names of the project itself, which its template has in capitals."""
        proj = self.make_project("fineftp-server", {
            "mud.toml": PACKAGE.format("fineftp_server"),
            "include/fineftp/fineftp_version.h.in":
                "#define VERSION \"@FINEFTP_SERVER_VERSION_MAJOR@.@FINEFTP_SERVER_VERSION_MINOR@"
                ".@FINEFTP_SERVER_VERSION_PATCH@\"\n",
            "src/main.cpp": SAY + "#include <fineftp/fineftp_version.h>\n"
                            "int main() { std::puts(VERSION); }\n"})
        self.assertEqual(self.mud("run", cwd=proj).out, "1.2.3\n")
