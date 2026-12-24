// The commands of a CMake file, read without running it.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace mud {

// One command of a CMake file, its arguments as written.
struct CMakeCommand {
  std::string name; // lower case
  std::vector<std::string> args;
  std::size_t line = 1;
  std::size_t open = 0;                       // the position of its '('
  std::size_t close = std::string_view::npos; // of the matching ')'; npos when there is none
};

// Reads CMake's language just far enough to list its commands and their arguments.
class CMakeReader {
public:
  explicit CMakeReader(std::string_view text) : text_(text) {}

  // The next command, or nothing at the end of the text.
  std::optional<CMakeCommand> next() {
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (is_space(c)) {
        advance();
      } else if (c == '#') {
        skip_comment();
      } else if (is_name_start(c)) {
        const std::size_t start = pos_;
        const std::size_t cmd_line = line_;
        while (pos_ < text_.size() && is_name_char(text_[pos_])) advance();
        CMakeCommand command{lower(text_.substr(start, pos_ - start)), {}, cmd_line};
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) advance();
        if (pos_ < text_.size() && text_[pos_] == '(') {
          command.open = pos_;
          advance();
          if (read_arguments(command.args)) command.close = pos_ - 1;
          return command;
        }
      } else {
        advance();
      }
    }
    return std::nullopt;
  }

private:
  static std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
  }
  static bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
  static bool is_name_start(char c) {
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
  }
  static bool is_name_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
  }

  char advance() {
    const char c = text_[pos_++];
    if (c == '\n') ++line_;
    return c;
  }

  void advance_to(std::size_t target) {
    while (pos_ < target) advance();
  }

  // At `[`: the length of a bracket opening `[==[`, or 0 when it is none.
  std::size_t bracket_open(std::size_t at, std::size_t& equals) const {
    std::size_t i = at + 1;
    while (i < text_.size() && text_[i] == '=') ++i;
    if (i < text_.size() && text_[i] == '[') {
      equals = i - at - 1;
      return i - at + 1;
    }
    return 0;
  }

  // Past the matching `]==]`; returns the text inside.
  std::string read_bracket(std::size_t open_length, std::size_t equals) {
    const std::string close = "]" + std::string(equals, '=') + "]";
    const std::size_t start = pos_ + open_length;
    const std::size_t end = text_.find(close, start);
    const std::size_t stop = end == std::string_view::npos ? text_.size() : end;
    advance_to(end == std::string_view::npos ? text_.size() : end + close.size());
    return std::string(text_.substr(start, stop - start));
  }

  void skip_comment() {
    std::size_t equals = 0;
    if (pos_ + 1 < text_.size() && text_[pos_ + 1] == '[') {
      advance();
      if (const std::size_t open = bracket_open(pos_, equals)) {
        read_bracket(open, equals);
        return;
      }
    }
    while (pos_ < text_.size() && text_[pos_] != '\n') advance();
  }

  // Past the ')' that ends the arguments; false when the text ends first.
  bool read_arguments(std::vector<std::string>& args) {
    int depth = 0;
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      std::size_t equals = 0;
      if (is_space(c)) {
        advance();
      } else if (c == '#') {
        skip_comment();
      } else if (c == '(') {
        ++depth;
        advance();
      } else if (c == ')') {
        advance();
        if (depth-- == 0) return true;
      } else if (c == '"') {
        std::string value;
        advance();
        while (pos_ < text_.size() && text_[pos_] != '"') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) advance();
          value += advance();
        }
        if (pos_ < text_.size()) advance();
        args.push_back(std::move(value));
      } else if (c == '[' && bracket_open(pos_, equals)) {
        args.push_back(read_bracket(bracket_open(pos_, equals), equals));
      } else {
        std::string value;
        while (pos_ < text_.size() && !is_space(text_[pos_]) && text_[pos_] != '(' &&
               text_[pos_] != ')' && text_[pos_] != '"' && text_[pos_] != '#') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) value += advance();
          value += advance();
        }
        args.push_back(std::move(value));
      }
    }
    return false;
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  std::size_t line_ = 1;
};

} // namespace mud
