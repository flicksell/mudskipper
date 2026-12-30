#include "util/build_output.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <utility>

#include "util/log.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

constexpr std::string_view clear_to_end = "\x1b[K"; // ends each step Ninja writes on a terminal

bool digits(std::string_view text) {
  return !text.empty() && std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; });
}

// "[3/10] Building C object a.o"
bool is_step(std::string_view line) {
  if (!line.starts_with('[')) {
    return false;
  }
  const std::size_t slash = line.find('/');
  const std::size_t close = line.find("] ");
  return slash != std::string_view::npos && close != std::string_view::npos && slash < close &&
         digits(line.substr(1, slash - 1)) && digits(line.substr(slash + 1, close - slash - 1));
}

// Whether the start of a line may still become one of Ninja's own, which is shown whole or not at
// all.
bool may_be_ninjas(std::string_view text) {
  if (text.starts_with('\r')) {
    text.remove_prefix(1);
  }
  const auto begins = [&](std::string_view head) {
    return head.starts_with(text.substr(0, head.size()));
  };
  return text.starts_with('[') || text.starts_with('\x1b') || begins("FAILED: ") || begins("ninja: ");
}

// The line with which CMake, which links for Visual C++, repeats the command that failed before
// what it printed: `LINK Pass 1: command "..." failed (exit code 1120) with the following output:`.
bool is_link_command(std::string_view line) {
  return line.find(": command \"") != std::string_view::npos &&
         line.ends_with(" with the following output:");
}

// Whether Ninja's last line only repeats that a step failed, which was shown, or that the user
// stopped it. Any other reason, such as `Error writing to deps log: Permission denied`, is said here
// alone.
bool says_nothing_more(std::string_view line) {
  constexpr std::string_view stopped = "ninja: build stopped: ";
  if (!line.starts_with(stopped)) {
    return false;
  }
  line.remove_prefix(stopped.size());
  return line.starts_with("subcommand") || line.starts_with("interrupted by user") ||
         line.starts_with("cannot make progress due to previous errors");
}

std::string held_file_help(std::string_view file) {
  return "`" + std::string(file) + "` is open in another program, such as a virus scanner: build again, "
         "and if it stays so, close that program";
}

} // namespace

std::string in_use_help(std::string_view output) {
  // LINK : fatal error LNK1168: cannot open bin\app.exe for writing
  // LINK : fatal error LNK1104: cannot open file 'bin\app.exe'
  // ld.exe: cannot open output file bin\app.exe: Permission denied
  constexpr std::pair<std::string_view, std::string_view> said[] = {
      {"LNK1168: cannot open ", " for writing"},
      {"LNK1104: cannot open file '", "'"},
      {"cannot open output file ", ": Permission denied"}};
  for (const auto& [before, after] : said) {
    const std::size_t at = output.find(before);
    if (at == std::string_view::npos) {
      continue;
    }
    std::string_view file = output.substr(at + before.size());
    file = file.substr(0, file.find_first_of("\r\n"));
    file = file.substr(0, file.rfind(after));
    if (file.ends_with(".exe") || file.ends_with(".dll")) {
      return "`" + std::string(file) + "` is in use: end it if it still runs, and build again";
    }
    // A library that the failed step makes; one that it only links is not there.
    std::string made(file);
    std::ranges::replace(made, '\\', '/');
    for (std::size_t line = output.find("FAILED: "); line != std::string_view::npos;
         line = output.find("FAILED: ", line + 1)) {
      const std::string_view failed = output.substr(line, output.find('\n', line) - line);
      if (failed.find(" " + made) != std::string_view::npos) {
        return held_file_help(file);
      }
    }
  }
  // a.cpp : fatal error C1083: Cannot open compiler generated file: 'C:\...\a.cpp.obj': Permission denied
  constexpr std::string_view object = "Cannot open compiler generated file: '";
  if (const std::size_t at = output.find(object); at != std::string_view::npos) {
    std::string_view file = output.substr(at + object.size());
    file = file.substr(0, file.find_first_of("\r\n"));
    if (file.ends_with("': Permission denied")) {
      file = file.substr(0, file.rfind("': "));
      return held_file_help(file.substr(file.find_last_of("\\/") + 1));
    }
  }
  return {};
}

std::string damaged_library_help(std::string_view output, const std::filesystem::path& store) {
  // CVTRES : fatal error CVT1107: 'C:\...\store\fmt-0123\lib\fmtd.lib' is corrupt
  // C:\...\store\fmt-0123\lib\fmtd.lib : fatal error LNK1136: invalid or corrupt file
  // /usr/bin/ld: /.../store/fmt-0123/lib/libfmt.a: file format not recognized
  // ld: archive member '/' not a mach-o file in '/.../store/fmt-0123/lib/libfmt.a'
  std::string folder = store.generic_string() + "/";
  while (!output.empty()) {
    std::string line(output.substr(0, output.find('\n')));
    output.remove_prefix(std::min(line.size() + 1, output.size()));
    const bool says = std::ranges::any_of(
        std::initializer_list<std::string_view>{"is corrupt", "corrupt file", "file format not recognized",
                                                "file truncated", "not a mach-o file", "unknown file type",
                                                "malformed archive", "truncated or malformed"},
        [&](std::string_view sign) { return line.find(sign) != std::string::npos; });
    if (!says) {
      continue;
    }
    std::ranges::replace(line, '\\', '/');
    const std::size_t at = line.find(folder);
    if (at == std::string::npos) {
      continue;
    }
    const std::string rest = line.substr(at + folder.size());
    const std::filesystem::path entry = store / rest.substr(0, rest.find('/'));
    return "a library in the store is damaged: delete " + entry.string() +
           " and build again, which makes it anew; on a build server, delete its cache";
  }
  return {};
}

std::vector<std::string> ended_tests(std::string_view junit) {
  std::vector<std::string> out;
  // <testcase name="parse" ...> <failure message="Exit code 0xc0000409"/> ... </testcase>
  constexpr std::string_view test = "<testcase name=\"";
  constexpr std::string_view failure = "<failure message=\"";
  constexpr std::string_view number = "Exit code 0x";
  for (std::size_t at = junit.find(test); at != std::string_view::npos;) {
    const std::size_t next = junit.find(test, at + 1);
    const std::string_view one = junit.substr(at + test.size(), next - at - test.size());
    at = next;
    const std::size_t failed = one.find(failure);
    if (failed == std::string_view::npos) {
      continue;
    }
    std::string_view why = one.substr(failed + failure.size());
    why = why.substr(0, why.find('"'));
    std::string by;
    if (why == "SEGFAULT") { // CTest has one word for both
      by = "an access violation or a stack overflow";
    } else if (why.starts_with(number)) {
      std::uint32_t code = 0;
      std::from_chars(why.data() + number.size(), why.data() + why.size(), code, 16);
      by = windows_ended_by(code);
    }
    if (!by.empty()) {
      out.push_back("test `" + std::string(one.substr(0, one.find('"'))) + "` was ended by " + by);
    }
  }
  return out;
}

std::string without_colour(std::string_view text) {
  std::string out;
  while (!text.empty()) {
    const std::size_t escape = std::min(text.find("\x1b["), text.size());
    out += text.substr(0, escape);
    text.remove_prefix(escape);
    if (text.empty()) {
      break;
    }
    const std::size_t end = text.find_first_not_of("0123456789;:", 2);
    if (end == std::string_view::npos) {
      break; // cut off
    }
    if (text[end] != 'm' && !text.starts_with(clear_to_end)) {
      out += text.substr(0, end); // another sequence
      text.remove_prefix(end);
      continue;
    }
    text.remove_prefix(end + 1);
  }
  return out;
}

std::string short_step(std::string_view text, std::string_view root) {
  std::string out(text);
  std::string slashed(text);
  std::ranges::replace(slashed, '\\', '/');
  const std::size_t files = slashed.find("CMakeFiles/");
  const std::size_t dir = files == std::string::npos ? files : slashed.find(".dir/", files);
  if (dir == std::string::npos || slashed.substr(files, dir - files).find(' ') != std::string::npos) {
    return out;
  }
  std::size_t end = dir + std::string_view(".dir/").size();
  std::size_t start = files;
  // CMake names the object of a source outside its folder by the whole path: /home/me/app/a.cpp
  // gives home/me/app/a.cpp.o, C:/my app/a.cpp gives C_/my_app/a.cpp.obj.
  std::string folder(root);
  std::ranges::replace(folder, '\\', '/');
  if (const std::size_t colon = folder.find(':'); colon != std::string::npos) {
    folder[colon] = '_';
  }
  std::ranges::replace(folder, ' ', '_');
  folder.erase(0, folder.find_first_not_of('/'));
  if (!folder.empty() && slashed.compare(end, folder.size() + 1, folder + "/") == 0) {
    end += folder.size() + 1;
    // The path says where the source is; the folder of the build before it, where its object goes.
    const std::size_t word = slashed.rfind(' ', files);
    start = word == std::string::npos ? 0 : word + 1;
  }
  // A name with letters beyond ASCII, which CMake writes in quotes.
  if (start > 0 && slashed[start - 1] == '\'') {
    --start;
  }
  if (slashed[start] == '\'' && slashed.ends_with('\'')) {
    out.pop_back();
  }
  return out.erase(start, end - start);
}

void BuildOutput::start() {
  const std::lock_guard lock(starting_);
  if (!started_) {
    started_ = true;
    if (options_.started) {
      options_.started();
    }
  }
}

// What follows is the output of the step shown last, which stays above it.
void BuildOutput::begin_output() {
  start();
  if (!step_.empty()) {
    own(std::exchange(step_, {}));
  }
}

// A line that mud makes of what Ninja says, with the name of a file or a target in it: such a
// name colours nothing and is written out like any other in what mud says.
void BuildOutput::own(std::string_view text) {
  printer_.finish();
  say(text);
}

void BuildOutput::show(std::string_view text) {
  begin_output();
  printer_.write(std::string(text) + "\n");
}

void BuildOutput::line(std::string_view text) {
  if (options_.everything) {
    start();
    printer_.write(std::string(text) + "\n");
    return;
  }
  const bool step = is_step(text);
  if (options_.steps_only) {
    if (step) {
      progress(short_step(without_colour(text), options_.root));
    }
    return;
  }
  const std::string plain = without_colour(text); // Ninja writes FAILED in red
  const bool of_ninja = plain.starts_with("ninja: ");
  const bool failed = plain.starts_with("FAILED: ");
  if (command_next_) {
    command_next_ = false;
    if (!std::exchange(configure_, false)) {
      command_ = text;
    }
    return;
  }
  if (!command_.empty()) {
    if (step || of_ninja || failed) {
      show(command_); // the step failed without a word
    }
    command_.clear();
  }
  if (is_link_command(plain)) {
    return; // only with --verbose, like Ninja's own line with the command
  }
  if (text == "ninja: no work to do." || says_nothing_more(text) ||
      text == "ninja: error: rebuilding 'build.ninja': subcommand failed") {
    return;
  }
  if (step) {
    start();
    const std::string name = short_step(plain, options_.root);
    regenerates_ = name.find("] Re-running CMake") != std::string::npos;
    if (options_.terminal) {
      printer_.finish();
      step_ = name;
      progress(step_);
    } else {
      own(name);
    }
    return;
  }
  if (failed) {
    std::string_view what = std::string_view(plain).substr(std::string_view("FAILED: ").size());
    if (what.starts_with("[code=")) { // since Ninja 1.13
      what.remove_prefix(std::min(what.find("] ") + 2, what.size()));
    }
    while (what.ends_with(' ')) {
      what.remove_suffix(1);
    }
    step_.clear();
    start();
    if (what == "build.ninja" || what.starts_with("build.ninja ")) {
      command_next_ = configure_ = true;
      return;
    }
    own("FAILED: " + short_step(what, options_.root));
    command_next_ = true;
    return;
  }
  if (regenerates_ && (plain.starts_with("-- Configuring done") || plain.starts_with("-- Generating done") ||
                       plain.starts_with("-- Build files have been written to: "))) {
    return; // that it went well, which the build going on says; what the project says is shown
  }
  show(text);
}

void BuildOutput::write(std::string_view text) {
  for (const char c : text) {
    if (c == '\n') {
      if (partial_.ends_with('\r')) {
        partial_.pop_back();
      }
      const std::string ended = std::exchange(partial_, {});
      if (open_line_) {
        printer_.write(ended + "\n");
        open_line_ = false;
      } else if (!ended.empty() || !after_step_) { // else the end of the step's own line
        after_step_ = false;
        line(ended);
      }
      after_step_ = false;
      continue;
    }
    if (c == '\r' && partial_.empty() && !open_line_) {
      continue; // on a terminal Ninja starts each step with one
    }
    partial_ += c;
    if (partial_.ends_with(clear_to_end)) {
      std::string_view step = std::string_view(partial_).substr(0, partial_.size() - clear_to_end.size());
      step.remove_prefix(step.starts_with('\r') ? 1 : 0);
      if (is_step(step)) {
        if (open_line_) {
          printer_.write("\n");
          open_line_ = false;
        }
        line(step);
        partial_.clear();
        after_step_ = true;
      }
    }
  }
  // A step that asks something does not end its line.
  if (options_.terminal && !options_.steps_only && !partial_.empty() && !command_next_ &&
      command_.empty() && !may_be_ninjas(partial_)) {
    if (!open_line_) {
      begin_output();
    }
    printer_.write(std::exchange(partial_, {}));
    open_line_ = true;
  }
}

void BuildOutput::finish() {
  if (!partial_.empty()) {
    const std::string last = std::exchange(partial_, {});
    if (open_line_) {
      printer_.write(last);
    } else {
      line(last);
    }
  }
  if (open_line_) {
    printer_.write("\n");
    open_line_ = false;
  }
  if (!command_.empty()) {
    show(command_);
    command_.clear();
  }
  printer_.finish();
  progress({});
  step_.clear();
}

} // namespace mud
