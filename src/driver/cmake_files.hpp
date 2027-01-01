// What the text of a project's CMake files says that one configure does not show: under which
// condition each command stands, for which systems that holds, and which files, definitions and
// libraries are named there. Rules: docs/contracts/pure.md, "Other systems".
#pragma once
#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace mud {

// The systems a command is for, worked out from the conditions around it.
struct Systems {
  enum class Holds { no, yes, maybe }; // maybe: it depends on something else as well
  std::array<Holds, 3> on = {Holds::yes, Holds::yes, Holds::yes}; // windows, macos, linux

  static constexpr std::array<std::string_view, 3> names = {"windows", "macos", "linux"};
  Holds holds(std::string_view system) const;
  bool everywhere() const;
  bool certain() const; // no `maybe`
  // The tables of mud.toml for them: {"unix"}, {"windows"}, {"windows", "linux"}; empty for every
  // system and for none.
  std::vector<std::string> tables() const;

  Systems operator&(const Systems& other) const;
  Systems operator|(const Systems& other) const;
  Systems operator!() const;
  bool operator==(const Systems&) const = default;
};

// The value of the condition of an if(), its words as CMakeReader gives them. Parentheses are not
// among those words: text with any is `maybe` wherever it is not decided without them.
// `known`: the options whose value is known, and the same on every system.
using KnownOptions = std::map<std::string, bool>;
Systems systems_of(const std::vector<std::string>& condition, bool parentheses = false,
                   const KnownOptions& known = {});

// A command of a CMake file, as written.
struct ScriptCommand {
  std::string file; // relative to the project, with `/`
  std::size_t line = 0;
  std::string name; // lower case
  std::vector<std::string> args;
  std::string text;      // the whole call
  Systems systems = {};
  std::string condition; // of the innermost if() that is not always true: "if(WIN32)"; or empty
};

// The commands of the CMake file `text`, called `file`.
std::vector<ScriptCommand> read_script(std::string_view text, const std::string& file,
                                       const KnownOptions& known = {});

// The file or pattern of the project that `argument` of a command in `file` names, relative to the
// project: below the folder of `file` or the project's, a variable for either at its start left
// out. Of another variable only what follows it counts, when one file of `files` (sorted) ends in
// that alone. Empty when it names none of `files`.
std::string named_file(std::string_view argument, std::string_view file,
                       const std::vector<std::string>& files);
// The files that `argument`, a pattern such as `src/win32/*.cpp`, matches.
std::vector<std::string> matched_files(std::string_view argument, std::string_view file,
                                       const std::vector<std::string>& files, bool recurse);

} // namespace mud
