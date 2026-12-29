// The programs a build for another system starts on this machine (toolchain.md, "Programs that run
// on this machine").
#include "doctest/doctest.h"

#include <set>
#include <string>
#include <vector>

#include "deps/host_programs.hpp"

using mud::deps::OwnProgram;
using Names = std::set<std::string>;

namespace {

const char* const ninja =
    "# Object build statements for EXECUTABLE target gen\n"
    "# Link build statements for EXECUTABLE target gen\n"
    "\n"
    "build bin/gen: CXX_EXECUTABLE_LINKER__gen_RelWithDebInfo CMakeFiles/gen.dir/gen.cpp.o\n"
    "  POST_BUILD = cd /b/x && gen --check\n"
    "# Link build statements for STATIC_LIBRARY target gen-lib\n"
    "build libgen-lib.a: CXX_STATIC_LIBRARY_LINKER__gen-lib_RelWithDebInfo a.o\n"
    "# Link build statements for EXECUTABLE target gen2\n"
    "build my$ bin/gen2.js | x: C_EXECUTABLE_LINKER__gen2_RelWithDebInfo CMakeFiles/gen2.o\n"
    "build a.c: CUSTOM_COMMAND bin/gen\n"
    "  COMMAND = cd /b/x && gen a.c && python3 /s/run.py --tool /b/x/bin/gen /b/x/bin/gen.txt\n"
    "  DESC = Generating with gen\n"
    "build b.c: CUSTOM_COMMAND\n"
    "  COMMAND = cd /b/x && /usr/bin/cmake -E copy /b/x/bin/gen /b/x/dist/gen && gen3 && genuine\n";

const std::vector<OwnProgram> programs = {{"gen", "bin/gen"}, {"gen2", "my bin/gen2.js"}};

} // namespace

TEST_CASE("host programs: what a build makes") {
  CHECK(mud::deps::own_programs(ninja) == programs);
  CHECK(mud::deps::own_programs("").empty());
  CHECK(mud::deps::own_programs("# Link build statements for EXECUTABLE target t\r\n"
                                "build bin\\t.exe | bin\\t.lib: C_EXECUTABLE_LINKER__t_Debug t.obj\r\n") ==
        std::vector<OwnProgram>{{"t", "bin/t.exe"}});
}

TEST_CASE("host programs: what the commands of a build start") {
  const auto used = [](const std::string& commands) {
    return mud::deps::own_programs_used(commands, programs, "/b/x");
  };
  CHECK(used("cd /b/x && gen a.c") == Names{"gen"});
  CHECK(used("cd /b/x && /b/x/bin/gen a.c") == Names{"gen"});
  CHECK(used("cd /b/x && perl run.pl /b/x/bin/gen") == Names{"gen"});
  CHECK(used("cd /b/x && \"/b/x/my bin/gen2.js\" a.c") == Names{"gen2"});
  CHECK(used(": && c++ -o bin/gen a.o && cd /b/x && gen2") == Names{"gen2"}); // after a link
  // Another name, a file that only begins so, and one that is copied.
  CHECK(used("cd /b/x && gen3 && /b/x/bin/gen.txt && generate gen").empty());
  CHECK(used("cd /b/x && /usr/bin/cmake -E copy /b/x/bin/gen /b/x/dist/gen").empty());
  CHECK(mud::deps::own_programs_used("cmd.exe /C \"cd /D C:\\b\\x && C:\\b\\x\\bin\\gen.exe a.c\"\n"
                                     "cmd.exe /C \"cd /D C:\\b\\x && tool\"",
                                     {{"gen", "bin/gen.exe"}, {"tool", "tool.exe"}}, "C:\\b\\x") ==
        Names{"gen", "tool"});
}

TEST_CASE("host programs: what an emulator starts stays its own") {
  // CMake writes the emulator before a target's name, and not before $<TARGET_FILE:...>.
  const std::string emulated = "cd /b/x && /usr/bin/qemu -L /r /b/x/bin/gen a.c";
  const std::string both = emulated + " && /b/x/bin/gen b.c";
  CHECK(mud::deps::own_programs_used(emulated, programs, "/b/x", "/usr/bin/qemu").empty());
  CHECK(mud::deps::own_programs_used("cd /b/x && \"/my q/qemu\" /b/x/bin/gen", programs, "/b/x",
                                     "/my q/qemu").empty());
  CHECK(mud::deps::own_programs_used(both, programs, "/b/x", "/usr/bin/qemu") == Names{"gen"});
  CHECK(mud::deps::with_programs("  COMMAND = " + both + "\n", programs, "/b/x", {{"gen", "/h/gen"}},
                                 "/usr/bin/qemu") ==
        "  COMMAND = " + emulated + " && /h/gen b.c\n");
}

TEST_CASE("host programs: what the commands start of a store entry") {
  const auto used = [](const std::string& commands) {
    return mud::deps::programs_used_of(commands, "/s/protobuf-1");
  };
  CHECK(used("cd /b && /s/protobuf-1/bin/protoc-29.3 --cpp_out=. a.proto") == Names{"bin/protoc-29.3"});
  CHECK(used("cd /b && x --plugin=/s/protobuf-1/lib/qt/libexec/moc;y") == Names{"lib/qt/libexec/moc"});
  CHECK(used("c++ -I/s/protobuf-1/include a.c /s/protobuf-1/lib/liba.a").empty());
  CHECK(used("cd /b && cmake -E copy_if_different /s/protobuf-1/bin/x.dll . && /s/protobuf-12/bin/protoc").empty());
  CHECK(mud::deps::programs_used_of("cmd.exe /C \"cd /D C:\\b && \"C:\\my s\\p-1\\bin\\protoc.exe\" a\"",
                                    "C:\\my s\\p-1") == Names{"bin/protoc.exe"});
}

TEST_CASE("host programs: a build.ninja that is given others") {
  const std::string text = mud::deps::with_programs(ninja, programs, "/b/x", {{"gen", "/h/gen"}});
  CHECK(text.find("  POST_BUILD = cd /b/x && /h/gen --check\n") != std::string::npos);
  CHECK(text.find("  COMMAND = cd /b/x && /h/gen a.c && python3 /s/run.py --tool /h/gen /b/x/bin/gen.txt\n") !=
        std::string::npos);
  // A command that starts it runs again when it changed.
  CHECK(text.find("build a.c: CUSTOM_COMMAND bin/gen | /h/gen\n") != std::string::npos);
  CHECK(text.find("build b.c: CUSTOM_COMMAND\n") != std::string::npos);
  // What builds it, what copies it and all else stay.
  for (const char* line : {"build bin/gen: CXX_EXECUTABLE_LINKER__gen_", "  DESC = Generating with gen\n",
                           "-E copy /b/x/bin/gen /b/x/dist/gen && gen3 && genuine\n"}) {
    CHECK(text.find(line) != std::string::npos);
  }
  CHECK(mud::deps::with_programs(ninja, programs, "/b/x", {}) == ninja);
  CHECK(mud::deps::with_programs("  COMMAND = cmd /C \"cd /D C:\\b && t a\"\n", {{"t", "t.exe"}}, "C:\\b",
                                 {{"t", "C:\\my $\\t.exe"}}) ==
        "  COMMAND = cmd /C \"cd /D C:\\b && \"C:\\my $$\\t.exe\" a\"\n");
}

TEST_CASE("host programs: an input of the commands that start them") {
  const auto given = [](const std::string& statement) {
    return mud::deps::with_programs("build " + statement + "\n  COMMAND = cd /b/x && gen a\n\nbuild z: phony y\n",
                                    programs, "/b/x", {{"gen", "/h$/my gen"}});
  };
  const std::string rest = "\n  COMMAND = cd /b/x && \"/h$$/my gen\" a\n\nbuild z: phony y\n";
  CHECK(given("a | b: CUSTOM_COMMAND c") == "build a | b: CUSTOM_COMMAND c | /h$$/my$ gen" + rest);
  CHECK(given("a: CUSTOM_COMMAND | c || d") == "build a: CUSTOM_COMMAND | c /h$$/my$ gen || d" + rest);
  CHECK(given("a$: | b: CUSTOM_COMMAND c || d") ==
        "build a$: | b: CUSTOM_COMMAND c | /h$$/my$ gen || d" + rest);
  // The build's own program, where those start here.
  CHECK(mud::deps::with_programs("build a: CUSTOM_COMMAND\n  COMMAND = cd /b/x && gen a\n", programs,
                                 "/b/x", {{"gen", "/b/x/bin/gen"}}) ==
        "build a: CUSTOM_COMMAND | bin/gen\n  COMMAND = cd /b/x && /b/x/bin/gen a\n");
}
