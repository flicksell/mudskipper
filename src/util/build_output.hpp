// What a user sees of Ninja's output. Rules: docs/contracts/cli.md, "Output".
#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/log.hpp"

namespace mud {

struct BuildOutputOptions {
  // On a terminal the steps are written over each other (progress()); elsewhere a line each.
  bool terminal = false;
  // --verbose: everything, as it comes.
  bool everything = false;
  // Only how far the build is, for a build whose output goes to a log.
  bool steps_only = false;
  // The project's folder, whose path Ninja repeats in the name of each object file.
  std::string root;
  // Called once, before the first thing shown.
  std::function<void()> started;
};

// Takes Ninja's output in pieces of any size and shows it: its steps, what they print, and of a
// step that failed its name and its output, with its command only when it printed nothing. Left
// out: that there was nothing to do, that the build stopped because a step failed, and that CMake's own run failed when
// Ninja started it: CMake has said why, and the step's name is every file that it would write. It
// prints through util/log.hpp:
// the steps and `FAILED:` as lines of mud's own, the rest as the output of a tool.
class BuildOutput {
public:
  explicit BuildOutput(BuildOutputOptions options) : options_(std::move(options)) {}

  void write(std::string_view text);
  void finish(); // at the end of the output

  // Says `started` when nothing was shown yet; from any thread.
  void start();

private:
  void line(std::string_view text);
  void begin_output();
  void show(std::string_view text);
  void own(std::string_view text);

  BuildOutputOptions options_;
  ToolPrinter printer_; // for all that is not a line of mud's own
  std::mutex starting_;
  bool started_ = false;
  std::string partial_;
  std::string step_;     // on a terminal, the step shown last
  std::string command_;  // of the failed step at hand, until it is known whether it printed
  bool command_next_ = false;
  bool configure_ = false; // the failed step at hand is CMake's own run
  bool regenerates_ = false; // the step shown last is CMake's run because a file it read has changed
  bool globs_ = false; // it is CMake's look for files that came or went
  bool after_step_ = false; // Ninja has not ended the line of its last step
  bool open_line_ = false;  // the last thing written has not ended its line
};

// What to do about a program, a DLL, a library or an object file that a step could not write, because
// it still runs or is open elsewhere; empty when `output` says no such thing.
std::string in_use_help(std::string_view output);

// What to do about a library in an entry of the store at `store` that the linker says is damaged; empty
// when `output` says no such thing. An entry whose files are gone or have another size is built again
// before it comes to that.
std::string damaged_library_help(std::string_view output, const std::filesystem::path& store);

// "test `parse` was ended by an access violation (0xC0000005)", for each test of `junit`, CTest's
// record of a run on Windows, that Windows ended. CTest names such an end by its number, or as
// SEGFAULT; for the other systems it has the words itself.
std::vector<std::string> ended_tests(std::string_view junit);

// `text` without the escape sequences that colour it or clear to its line's end. Any other stays.
std::string without_colour(std::string_view text);

// Ninja's `text` for a step or an output, without the folders CMake puts an object file in:
// "Building CXX object CMakeFiles/app.dir/src/a.cpp.o" gives "Building CXX object src/a.cpp.o",
// and so does a file named by its whole path in the project at `root`.
std::string short_step(std::string_view text, std::string_view root);

} // namespace mud
