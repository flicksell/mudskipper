// `files` and `gui` of a [[bin]]: docs/contracts/manifest.md, "Files beside a program" and "A program
// with windows".
#include <map>
#include <string>

#include "helpers.hpp"
#include "model/entry_point.hpp"

using namespace model_test;

namespace {

std::string bin(const std::string& name, const std::string& rest) {
  return "[[bin]]\nname = \"" + name + "\"\nmain = \"src/" + name + ".cpp\"\n" + rest + "\n";
}

// Where a program with windows starts, for a main file of `text` and a library of `library`.
std::string entry(const std::string& text, const std::string& library = "") {
  const std::map<std::string, std::string> files = {{"src/a.cpp", text}, {"src/lib.cpp", library}};
  mud::Package package = resolve_ok(manifest(bin("a", "gui = true")), {"src/a.cpp", "src/lib.cpp"});
  mud::find_entry_points(package, [&](const std::string& file) { return files.at(file); });
  return package.executables.at(0).windows_entry;
}

} // namespace

TEST_CASE("model: what is put beside the programs has one name for one thing") {
  const Strings files = {"src/a.cpp", "src/b.cpp", "tests/t.cpp"};
  const auto error = [&](const std::string& a, const std::string& b) {
    return resolve_error(manifest(bin("a", "files = [" + a + "]") + bin("b", "files = [" + b + "]")),
                         files)
        .message;
  };
  const mud::Package both = resolve_ok(
      manifest(bin("a", "files = [\"x/Data\", \"k\", \"k\"]") + bin("b", "files = [\"x/Data\"]")), files);
  CHECK(both.executables[0].files == Strings{"k", "x/Data"});

  CHECK(error("\"x/data\"", "\"y/Data\"") ==
        "`files` names both `x/data` and `y/Data`, which would be one thing beside the programs");
  CHECK(error("\"x/B\"", "\"y\"") ==
        "`files` of executable `a` names `x/B`, which would go where executable `b` is built");
  CHECK(error("\"x/test_t\"", "\"y\"") ==
        "`files` of executable `a` names `x/test_t`, which would go where test `t` is built");
}

TEST_CASE("model: where a program with windows starts on Windows") {
  CHECK(entry("int main() {}") == "mainCRTStartup");
  CHECK(entry("int wmain(int, wchar_t**) {}") == "wmainCRTStartup");
  CHECK(entry("#ifdef _WIN32\nint WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {}\n#else\n"
              "int main() {}\n#endif\n") == "");
  CHECK(entry("int APIENTRY wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {}") == "");
  // Not where it is only spoken of.
  CHECK(entry("// no WinMain\n/* nor\nwmain */ const char* a = \"\\\" WinMain\"; int main() {}") ==
        "mainCRTStartup");
  // A library that starts its programs.
  CHECK(entry("int app_main() {}", "int WINAPI WinMain() { return app_main(); }") == "");

  // It is part of what the build is written from.
  mud::Package package = resolve_ok(manifest(bin("a", "gui = true")), {"src/a.cpp"});
  CHECK(mud::read_from_files(package) == "bin_a mainCRTStartup\n");
}
