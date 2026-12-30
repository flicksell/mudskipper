#include "deps/failure.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace mud::deps {
namespace {

constexpr std::size_t npos = std::string_view::npos;

bool contains(std::string_view text, std::string_view part) { return text.find(part) != npos; }

bool path_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
         c == '-' || c == '+' || c == '@' || c == '.' || c == '/';
}

// Whether a path that ends before `rest` ends there: not `third_party/foo` of `third_party/foobar`
// or `third_party/foo.txt`, but that of `third_party/foo/x.h` and of `third_party/foo.` at the end
// of a sentence.
bool ends_path(std::string_view rest) {
  return rest.empty() || rest.front() == '/' || !path_char(rest.front()) ||
         (rest.front() == '.' && (rest.size() == 1 || !path_char(rest[1])));
}

// Whether `line`, with `/` in its paths, names `folder` or a path in it.
bool names_folder(std::string_view line, const std::string& folder,
                  const std::vector<std::string>& roots) {
  for (const std::string& root : roots) {
    const std::string whole = root + "/" + folder;
    for (std::size_t at = line.find(whole); at != npos; at = line.find(whole, at + 1)) {
      if (ends_path(line.substr(at + whole.size()))) {
        return true;
      }
    }
  }
  for (std::size_t at = line.find(folder); at != npos; at = line.find(folder, at + 1)) {
    // Relative: at the start of a path, after no more than `./` and `../`.
    std::size_t start = at;
    while (start >= 2 && line.substr(start - 2, 2) == "./") {
      start -= start >= 3 && line[start - 3] == '.' ? 3 : 2;
    }
    const bool flag = start >= 2 && line[start - 1] == 'I' && // -Ithird_party/foo
                      (line[start - 2] == '-' || line[start - 2] == '/');
    if (start > 0 && path_char(line[start - 1]) && !flag) {
      continue;
    }
    const std::string_view rest = line.substr(at + folder.size());
    // A single word such as `glm` is a path only with something after it.
    if (contains(folder, "/") ? ends_path(rest) : rest.starts_with('/')) {
      return true;
    }
  }
  return false;
}

bool is_command(std::string_view line) {
  if (line.starts_with("$ ")) { // as mud writes the commands it runs
    return true;
  }
  for (const std::string_view flag : {" -I", " -isystem", " /I", " -external:I", " -D", " /D"}) {
    if (contains(line, flag)) {
      return true;
    }
  }
  return false;
}

// The header `line` says is missing, as the source writes it; empty when it says no such thing.
std::string_view missing_header(std::string_view line) {
  const auto between = [&](std::string_view before, std::string_view after) -> std::string_view {
    const std::size_t begin = line.find(before);
    if (begin == npos) {
      return {};
    }
    const std::string_view rest = line.substr(begin + before.size());
    const std::size_t end = rest.find(after);
    return end == npos ? std::string_view() : rest.substr(0, end);
  };
  if (const auto clang = between("fatal error: '", "' file not found"); !clang.empty()) {
    return clang;
  }
  if (const auto gcc = between("fatal error: ", ": No such file or directory"); !gcc.empty()) {
    return gcc;
  }
  return between("Cannot open include file: '", "'");
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  });
  return out;
}

} // namespace

bool foreign_program(std::string_view output, std::string_view build_ninja) {
  constexpr std::string_view signs[] = {"Exec format error", "cannot execute binary file",
                                        "Bad CPU type in executable", // macOS
                                        "is not compatible with the version of Windows"};
  if (std::ranges::any_of(signs, [&](std::string_view sign) { return contains(output, sign); })) {
    return true;
  }
  const std::string name = absent_program(output, build_ninja);
  return !name.empty() && contains(build_ninja, " for EXECUTABLE target " + name + "\n");
}

std::string absent_program(std::string_view output, std::string_view build_ninja) {
  // "/bin/sh: 1: moc: not found", "/bin/sh: moc: command not found", "sh: line 1: moc: command ...".
  while (!output.empty()) {
    const std::size_t end = std::min(output.find('\n'), output.size());
    std::string_view line = output.substr(0, end);
    output.remove_prefix(std::min(end + 1, output.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    // "'moc' is not recognized as an internal or external command,"
    if (const std::size_t at = line.find("' is not recognized as an internal or external command");
        at != npos && line.starts_with('\'')) {
      return std::string(line.substr(1, at - 1));
    }
    // "ninja: error: 'sub/moc', needed by 'a.cpp', missing and no known rule to make it"
    constexpr std::string_view no_rule = "ninja: error: '";
    if (const std::size_t at = line.find("', needed by '");
        at != npos && line.starts_with(no_rule)) {
      const std::string_view file = line.substr(no_rule.size(), at - no_rule.size());
      const std::string name(file.substr(file.rfind('/') == npos ? 0 : file.rfind('/') + 1));
      return contains(build_ninja, "&& " + name + " ") ? name : std::string();
    }
    for (const std::string_view ending : {": command not found", ": not found"}) {
      if (!line.ends_with(ending)) {
        continue;
      }
      line.remove_suffix(ending.size());
      const std::size_t space = line.rfind(' ');
      return std::string(space == npos ? line : line.substr(space + 1));
    }
  }
  return {};
}

std::optional<std::string> unfetched_submodule(std::string_view output,
                                               const std::vector<std::string>& folders,
                                               const std::vector<std::string>& roots) {
  std::string text(output);
  std::replace(text.begin(), text.end(), '\\', '/');
  const bool marked = text.starts_with("CMake Error") || contains(text, "\nCMake Error") ||
                      text.starts_with("FAILED: ") || contains(text, "\nFAILED: ");
  bool speaks_of_submodules = false;
  bool cmake_error = false;    // in the text of one, which is indented
  bool failed_command = false; // after `FAILED: `, up to the next step
  bool command_next = false;
  std::string command; // the one that failed, or without marks the last one seen
  for (std::string_view rest = text; !rest.empty();) {
    const std::size_t newline = rest.find('\n');
    std::string_view line = rest.substr(0, newline);
    rest.remove_prefix(newline == npos ? rest.size() : newline + 1);
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (command_next || is_command(line)) {
      command = line;
      command_next = false;
      continue;
    }
    if (line.starts_with("FAILED: ")) {
      failed_command = command_next = true;
      continue;
    }
    if (line.starts_with("CMake Error")) {
      cmake_error = true;
    } else if (!line.empty() && line.front() != ' ') {
      cmake_error = false;
      failed_command = failed_command && !line.starts_with('[');
    }
    if (marked && !cmake_error && !failed_command && !line.starts_with("ninja: error: ")) {
      continue;
    }
    for (const std::string& folder : folders) {
      if (names_folder(line, folder, roots)) {
        return folder;
      }
    }
    const std::string_view header = missing_header(line);
    if (contains(header.substr(header.rfind('/') == npos ? 0 : header.rfind('/')), ".")) {
      for (const std::string& folder : folders) {
        if (names_folder(command, folder, roots)) {
          return folder;
        }
      }
    }
    speaks_of_submodules = speaks_of_submodules || contains(lower(line), "submodule");
  }
  if (speaks_of_submodules && !folders.empty()) {
    return std::string();
  }
  return std::nullopt;
}

std::vector<std::string> missing_modules(std::string_view output) {
  std::vector<std::string> modules;
  bool listed = false;
  while (!output.empty()) {
    std::string_view line = output.substr(0, output.find('\n'));
    output.remove_prefix(std::min(line.size() + 1, output.size()));
    line.remove_prefix(std::min(line.find_first_not_of(' '), line.size()));
    if (contains(line, "required packages were not found:")) {
      listed = true;
    } else if (listed && line.starts_with("- ")) {
      line.remove_prefix(2);
      modules.emplace_back(line.substr(0, line.find_first_of("<>=! \r")));
    } else if (listed && line.find_first_not_of('\r') != npos) {
      listed = false;
    }
  }
  return modules;
}

} // namespace mud::deps
