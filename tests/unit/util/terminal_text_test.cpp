#include "doctest/doctest.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <set>
#include <sstream>
#include <string>
#include <string_view>

#include "test_support.hpp"
#include "util/terminal_text.hpp"

namespace fs = std::filesystem;
using mud::plain_text;

namespace {

std::string tool_text(std::string_view text) {
  mud::ToolText whole;
  std::string out = whole.next(text);
  out += whole.end();
  // The same whatever the pieces it comes in.
  mud::ToolText bytes;
  std::string piecewise;
  for (const char c : text) {
    piecewise += bytes.next(std::string_view(&c, 1));
  }
  piecewise += bytes.end();
  CHECK(piecewise == out);
  return out;
}

// Whether a line of code names, outside a string, something of the libraries that prints.
bool prints(const std::string& line) {
  const auto part_of_name = [](char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
  };
  for (const std::string_view name :
       {"printf", "fprintf", "vprintf", "vfprintf", "puts", "fputs", "putc", "fputc", "putchar",
        "fwrite", "perror", "WriteConsoleA", "WriteConsoleW", "cout", "cerr", "clog", "println"}) {
    for (std::size_t at = line.find(name); at != std::string::npos; at = line.find(name, at + 1)) {
      const std::size_t end = at + name.size();
      if ((at == 0 || !part_of_name(line[at - 1])) &&
          (end == line.size() || !part_of_name(line[end])) &&
          std::count(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(at), '"') % 2 == 0) {
        return true;
      }
    }
  }
  return line.find("std::print(") != std::string::npos;
}

} // namespace

TEST_CASE("plain_text writes control characters out") {
  CHECK(plain_text("name 1.0\n\tnext: \xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x90\x9f") ==
        "name 1.0\n\tnext: \xc3\xa9 \xe2\x9c\x93 \xf0\x9f\x90\x9f");
  CHECK(plain_text("x\x1b[2K\x1b]0;title\x07") == "x\\x1b[2K\\x1b]0;title\\x07");
  CHECK(plain_text("a\rb\r\nc\bd\x7f") == "a\\x0db\nc\\x08d\\x7f");
  CHECK(plain_text(std::string_view("a\0b", 3)) == "a\\x00b");
  CHECK(plain_text("a\xc2\x9b" "2Kb") == "a\\x9b2Kb"); // the CSI of one character
  CHECK(plain_text("a\xe2\x80\xae" "b\xe2\x81\xa6" "c") == "a\\u202eb\\u2066c");
#ifndef _WIN32
  CHECK(plain_text("a\x9b" "2K\xe9") == "a\\x9b2K\xe9");
#endif
}

TEST_CASE("the output of a tool keeps its colours and nothing else that a terminal obeys") {
  CHECK(tool_text("a.c:1: \x1b[01;31merror: \x1b[0mno\n") == "a.c:1: \x1b[01;31merror: \x1b[0mno\n");
  CHECK(tool_text("\x1b[38;5;8mgrey\x1b[m \x1b[48;2;8;8;8mdark\x1b[0m") ==
        "\x1b[38;5;8mgrey\x1b[m \x1b[48;2;8;8;8mdark\x1b[0m");
  // Clearing, moving, a title, a link, another character set, a reset of the terminal.
  CHECK(tool_text("a\x1b[2K\x1b[1A\x1b[?25l\x1b]0;title\x07" "b\x1b]8;;http://x\x1b\\c\x1b(0d\x1b" "ce") ==
        "abcde");
  CHECK(tool_text("a\xc2\x9b" "1Ab\b\x7f\x07\xe2\x80\xae" "c") == "a1Abc");
  // Text that would be hidden.
  CHECK(tool_text("a\x1b[8mb\x1b[1;08mc") == "abc");
  // A line is not written over.
  CHECK(tool_text("10%\r20%\r\ndone\r\n\r") == "10%\n20%\ndone\n\n");
  // A sequence without an end hides nothing.
  CHECK(tool_text("a\x1b]0;b\nc\n\x1b[31") == "a0;b\nc\n");
  // A colour that is left on ends with the output.
  CHECK(tool_text("\x1b[31mred") == "\x1b[31mred\x1b[0m");
}

TEST_CASE("only util/log.cpp prints") {
  // Whoever prints another way lets the text of a project, an index or a tool do to the terminal
  // what it says.
  const fs::path src = fs::path(MUD_TEST_DATA_DIR).parent_path() / "src";
  std::string found;
  int files = 0;
  for (const fs::directory_entry& entry : fs::recursive_directory_iterator(src)) {
    const std::string extension = entry.path().extension().string();
    if (extension != ".cpp" && extension != ".hpp") {
      continue;
    }
    ++files;
    std::istringstream text(test::get(entry.path()));
    std::string line;
    while (std::getline(text, line)) {
      const std::size_t code = line.find_first_not_of(" \t");
      if (code == std::string::npos || line.compare(code, 2, "//") == 0 || line[code] == '#') {
        continue;
      }
      if (prints(line)) {
        found += entry.path().filename().string() + ": " + line.substr(code) + "\n";
      }
    }
  }
  CHECK(files > 50);
  // Beside it only mud's pkg-config, which answers another program. (util/process.cpp passes on the
  // bytes of a tool, when capture_and_print asks for that.)
  std::multiset<std::string> lines;
  std::istringstream text(found);
  for (std::string line; std::getline(text, line);) {
    lines.insert(line);
  }
  CHECK(lines == std::multiset<std::string>{
                     "cli.cpp: std::fwrite(output.err.data(), 1, output.err.size(), stderr);",
                     "cli.cpp: std::fwrite(output.out.data(), 1, output.out.size(), stdout);",
                     "log.cpp: (void)!std::fwrite(text.data(), 1, text.size(), to);"});
}
