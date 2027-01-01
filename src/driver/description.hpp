// What a configured build says of itself, read from CMake's File API reply, from CTest's files and
// from the generated headers in the build folder. Rules: docs/contracts/pure.md.
#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/result.hpp"

namespace mud {

// A command of a CMake file: where it is, relative to the project with `/`, or absolute outside it.
struct CMakePlace {
  std::string file;
  std::size_t line = 0;
  std::string command;
  bool operator==(const CMakePlace&) const = default;
};

// A definition, include folder, flag or library of a target, and the commands that gave it to the
// target, the innermost first. Empty for what CMake itself or a variable of the cache gave.
struct BuildItem {
  std::string text;
  std::vector<CMakePlace> from = {};
  // Of a target_link_libraries: it came along with something the target links.
  bool inherited() const { return !from.empty() && from.front().command == "target_link_libraries"; }
};

// The sources of a target that are compiled alike.
struct CompileGroup {
  std::string language;            // "C", "CXX", "OBJC", "RC", ...; "MANIFEST", which nothing compiles
  std::string standard;            // "17"; the compiler's default when the build names none; or empty
  bool named_standard = false;     // the build names it
  bool extensions = true;          // -std=gnu17, or no -std at all
  std::vector<BuildItem> defines;  // NAME or NAME=VALUE
  std::vector<BuildItem> includes; // folders of the project, and in the build folder as <build>/...
  std::vector<BuildItem> quoted;   // the same, which only #include "..." looks in
  std::vector<BuildItem> flags;    // those that change what the code means; a flag with its value is one
};

struct BuildSource {
  std::string path;  // relative to the project; of a generated one, relative to the build folder
  bool generated = false;
  std::size_t group = 0; // in BuildTarget::groups
  std::vector<CMakePlace> from = {};
};

struct BuildTarget {
  enum class Kind { program, static_library, shared_library, module, objects, interface };
  Kind kind = Kind::program;
  std::string id;
  std::string name;
  std::string output; // the program's name on disk, without .exe; of others `name`
  std::string folder; // of its CMakeLists.txt, relative to the project; "." for the top
  std::vector<CMakePlace> from = {};
  std::vector<BuildSource> sources = {}; // what is compiled; behind a unity build the real ones
  std::vector<std::string> generated = {}; // file names it has made in the build and does not compile
  std::vector<CompileGroup> groups = {};
  std::vector<std::string> uses = {};    // ids of the project's targets it links, also through others
  std::vector<BuildItem> links = {};     // what it links itself: an imported target, or as written
  std::vector<BuildItem> linked = {};    // a program: each library of the link, none of the project's
  std::vector<BuildItem> link_flags = {};
  std::vector<std::string> interface_includes = {}; // folders of the project that its users get

  bool is_library() const { return kind != Kind::program; }
};

// A target that a package brought.
struct ImportedTarget {
  std::string name;
  std::vector<CMakePlace> from = {}; // the find_package() of the project, last
};

struct BuildTest {
  std::string name;
  std::string target;            // the name of the program of the project that it runs, or empty
  std::vector<std::string> args; // with another program, that one first
  std::map<std::string, std::string> properties; // those a project sets
  bool discovered = false;       // found in the program once it is built (gtest_discover_tests)
  std::string folder;            // where CTest looks for a program that is named as `./x`
  CMakePlace from = {};
};

struct GeneratedHeader {
  std::string path;                // relative to the build folder
  std::optional<std::string> text; // of one that the configure made, not of one that the build makes
};

struct BuildDescription {
  std::filesystem::path root;
  std::filesystem::path build_dir;
  std::vector<BuildTarget> targets; // the project's own, sorted by name
  std::vector<ImportedTarget> imported;
  std::vector<BuildTest> tests;
  // The project() calls below the top one: name and folder.
  std::vector<std::pair<std::string, std::string>> subprojects;
  // The generated headers a target can include, by file name.
  std::map<std::string, GeneratedHeader> headers;
  // Whether the reply has BuildTarget::links and the imported targets, and interface_includes: those
  // of CMake 4.2, and of a newer one, do.
  bool has_links = false;
  bool has_interfaces = false;
  std::map<std::string, std::string> cache;  // CMakeCache.txt
  std::map<std::string, std::string> cache_types;

  const BuildTarget* find(std::string_view id) const;
};

// Reads the build in `build_dir` of the project in `root`, which must have been configured. Targets
// whose CMakeLists.txt is not in the project (FetchContent's) are left out, and so are those that
// compile nothing and give nothing.
Result<BuildDescription> describe_build(const std::filesystem::path& root,
                                        const std::filesystem::path& build_dir);

// The words of a fragment of a command line, without the quotes.
std::vector<std::string> command_words(std::string_view text);
// Whether a compiler flag changes nothing that the code means: warnings, optimisation, debug
// information, and what mud passes by itself.
bool is_idle_flag(std::string_view flag);
// "17" of -std=gnu++1z and /std:c++17; empty for another flag.
std::string standard_of(std::string_view flag, bool& extensions);

// The tests a CTestTestfile.cmake registers, those of its subdirs() too.
std::vector<BuildTest> read_tests(const std::filesystem::path& build_dir);

} // namespace mud
