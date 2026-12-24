#include "util/terminal_text.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace mud {
namespace {

constexpr char escape = '\x1b';

struct Character {
  std::size_t length = 1;
  std::uint32_t code = 0;
  bool valid = true;
  bool cut = false; // the text ends inside it
};

// The UTF-8 character at the start of `text`, which is not empty.
Character character_at(std::string_view text) {
  const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
  const unsigned char first = byte(0);
  if (first < 0x80) {
    return {1, first};
  }
  const std::size_t length = first >= 0xF0 && first < 0xF5   ? 4
                             : first >= 0xE0 && first < 0xF0 ? 3
                             : first >= 0xC2 && first < 0xE0 ? 2
                                                             : 0;
  if (length == 0) {
    return {1, first, false};
  }
  std::uint32_t code = first & (0xFFU >> (length + 1));
  for (std::size_t i = 1; i < length; ++i) {
    if (i == text.size()) {
      return {i, 0, false, true};
    }
    if ((byte(i) & 0xC0U) != 0x80U) {
      return {1, first, false};
    }
    code = (code << 6U) | (byte(i) & 0x3FU);
  }
  return {length, code};
}

// Whether a character does something to a terminal or to the order of what is read, other than
// the newline and the tab.
bool is_control(const Character& character) {
  const std::uint32_t code = character.code;
  if (!character.valid) {
#ifdef _WIN32
    return false; // a compiler's message in the machine's code page, which the console reads
#else
    return code >= 0x80 && code < 0xA0; // control characters where the terminal is not UTF-8
#endif
  }
  return (code < 0x20 && code != '\n' && code != '\t') || (code >= 0x7F && code < 0xA0) ||
         (code >= 0x2028 && code <= 0x202E) || (code >= 0x2066 && code <= 0x2069);
}

// The parameters of `ESC [ <parameters> m`: whether they do no more than colour, and whether they
// leave a colour on.
struct Rendition {
  bool shown = true;
  bool on = false;
};
Rendition rendition(std::string_view parameters) {
  Rendition result;
  int skip = 0; // of a colour given by numbers: `38;5;<n>`, `38;2;<r>;<g>;<b>`
  bool kind = false;
  while (true) {
    const std::size_t end = std::min(parameters.find(';'), parameters.size());
    const std::string_view one = parameters.substr(0, end);
    if (one.find_first_not_of("0123456789:") != std::string_view::npos) {
      return {false, false};
    }
    const std::string_view number = one.substr(0, one.find(':'));
    if (kind) {
      kind = false;
      skip = number == "5" ? 1 : number == "2" ? 3 : 0;
    } else if (skip > 0) {
      --skip;
    } else {
      const std::size_t digits = number.find_first_not_of('0');
      const std::string_view value =
          digits == std::string_view::npos ? std::string_view() : number.substr(digits);
      if (value == "8") {
        return {false, false}; // conceals what follows
      }
      kind = one == number && (value == "38" || value == "48" || value == "58");
      result.on = !value.empty();
    }
    if (end == parameters.size()) {
      return result;
    }
    parameters.remove_prefix(end + 1);
  }
}

constexpr std::size_t longest_sequence = 4096; // more is no sequence but text

} // namespace

std::string plain_text(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  while (!text.empty()) {
    const Character character = character_at(text);
    const std::string_view bytes = text.substr(0, character.length);
    text.remove_prefix(character.length);
    if (bytes == "\r" && text.starts_with('\n')) {
      continue;
    }
    if (is_control(character)) {
      char written[8];
      (void)std::snprintf(written, sizeof written, character.code < 0x100 ? "\\x%02x" : "\\u%04x",
                          static_cast<unsigned>(character.code));
      out += written;
    } else {
      out += bytes;
    }
  }
  return out;
}

std::string ToolText::next(std::string_view piece) {
  open_ += piece;
  return filter(false);
}

std::string ToolText::end() {
  std::string out = filter(true);
  if (std::exchange(coloured_, false)) {
    out += "\x1b[0m";
  }
  return out;
}

std::string ToolText::filter(bool last) {
  std::string out;
  std::string_view text = open_;
  // Takes the escape sequence at the start of `text`. False when it goes on in the next piece.
  const auto take_sequence = [&] {
    if (text.size() == 1) {
      return last ? (text.remove_prefix(1), true) : false;
    }
    const char kind = text[1];
    std::size_t end = 2;
    const auto unfinished = [&] { return end == text.size() && !last && end < longest_sequence; };
    if (kind == '[') {
      const std::size_t begin = end;
      while (end < text.size() && text[end] >= 0x20 && text[end] < 0x40) {
        ++end;
      }
      if (unfinished()) {
        return false;
      }
      if (end < text.size() && text[end] == 'm') {
        const Rendition asked = rendition(text.substr(begin, end - begin));
        if (asked.shown) {
          out += text.substr(0, end + 1);
          coloured_ = asked.on;
        }
      }
      if (end < text.size() && text[end] >= 0x40 && text[end] < 0x7F) {
        ++end;
      }
    } else if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' || kind == '_') {
      // A title, a link: up to a bell or `ESC \`. One that its line does not end is left open to
      // swallow what follows: only its start is taken.
      while (end < text.size() && text[end] != '\a' && text[end] != '\n' && text[end] != escape) {
        ++end;
      }
      if (unfinished() || (end + 1 == text.size() && text[end] == escape && !last)) {
        return false;
      }
      if (end < text.size() && text[end] == '\a') {
        ++end;
      } else if (text.substr(end).starts_with("\x1b\\")) {
        end += 2;
      } else {
        end = 2;
      }
    } else {
      end = 1;
      while (end < text.size() && text[end] >= 0x20 && text[end] < 0x30) {
        ++end;
      }
      if (unfinished()) {
        return false;
      }
      if (end < text.size() && text[end] >= 0x30 && text[end] < 0x7F) {
        ++end;
      }
    }
    text.remove_prefix(end);
    return true;
  };
  while (!text.empty()) {
    if (text.front() == escape) {
      if (!take_sequence()) {
        break;
      }
      continue;
    }
    if (text.front() == '\r') {
      const std::size_t after = text.find_first_not_of('\r');
      if (after == std::string_view::npos && !last) {
        break; // before a newline it belongs to it
      }
      text.remove_prefix(std::min(after, text.size()));
      if (!text.starts_with('\n')) {
        out += '\n';
      }
      continue;
    }
    const Character character = character_at(text);
    if (character.cut && !last) {
      break;
    }
    if (!is_control(character)) {
      out += text.substr(0, character.length);
    }
    text.remove_prefix(character.length);
  }
  open_ = std::string(text);
  return out;
}

} // namespace mud
