// Byte-preserving edits to mud.toml for `mud add` and `mud remove`.
// Rules: docs/contracts/cli.md (`mud add` and `mud remove`).
#include "manifest/manifest.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "spec/spec.hpp"
#include "tomlplusplus/toml.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }
bool is_hex_digit(char c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
bool is_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), is_hex_digit);
}
bool is_bare_key_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || is_digit(c) || c == '_' || c == '-';
}

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string_view detect_newline(std::string_view text) {
  const std::size_t lf = text.find('\n');
  if (lf != std::string_view::npos && lf > 0 && text[lf - 1] == '\r') return "\r\n";
  return "\n";
}

std::string quote_toml_string(std::string_view text) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(text.size() + 2);
  out += '"';
  for (const unsigned char c : text) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20 || c == 0x7f) {
          out += "\\u00";
          out += hex[(c >> 4) & 0x0f];
          out += hex[c & 0x0f];
        } else {
          out += static_cast<char>(c);
        }
        break;
    }
  }
  out += '"';
  return out;
}

std::string format_key(std::string_view key) {
  if (!key.empty() && std::all_of(key.begin(), key.end(), is_bare_key_char)) {
    return std::string(key);
  }
  return quote_toml_string(key);
}

// The end of an entry's table: its `profiles`, when it has any, and the brace.
std::string entry_end(const Limits& only) {
  const std::string limits = limits_toml(only);
  return (limits.empty() ? "" : ", " + limits) + " }";
}

Result<std::string> format_dependency(const Dependency& dependency) {
  if (!is_package_name(dependency.name)) {
    return fail("invalid dependency name " + ticked(dependency.name),
                "a dependency name starts with a lower-case letter or a digit and continues with "
                "lower-case letters, digits, `_`, `.`, `+` or `-`",
                exit_usage);
  }

  const std::string key = format_key(dependency.name);
  const std::string end = entry_end(dependency.only);
  if (!dependency.source) {
    std::string version = dependency.version.empty() ? "*" : dependency.version;
    if (version != "*" && !is_library_version(version)) {
      return fail("invalid version for " + ticked(dependency.name) + ": " + ticked(version),
                  "write one to four numbers separated by dots (such as \"12\" or \"1.3.2\"), or "
                  "\"*\" for any",
                  exit_usage);
    }
    return key + " = " +
           (dependency.only.empty() ? quote_toml_string(version)
                             : "{ version = " + quote_toml_string(version) + end);
  }

  if (const auto* git = std::get_if<GitSource>(&*dependency.source)) {
    if (git->url.empty()) {
      return fail("git source for " + ticked(dependency.name) + " has an empty URL", {},
                  exit_usage);
    }
    const int refs = (!git->tag.empty() ? 1 : 0) + (!git->rev.empty() ? 1 : 0) +
                     (!git->branch.empty() ? 1 : 0);
    if (refs > 1) {
      return fail(ticked(dependency.name) + " takes at most one of `tag`, `rev` or `branch`", {},
                  exit_usage);
    }
    std::string line = key + " = { git = " + quote_toml_string(git->url);
    if (!git->tag.empty()) {
      line += ", tag = " + quote_toml_string(git->tag);
    } else if (!git->branch.empty()) {
      line += ", branch = " + quote_toml_string(git->branch);
    } else if (!git->rev.empty()) {
      if (!is_hex(git->rev, 40)) {
        return fail("`rev` for " + ticked(dependency.name) + " must be 40 hexadecimal characters",
                    {}, exit_usage);
      }
      line += ", rev = " + quote_toml_string(ascii_lower(git->rev));
    }
    line += end;
    return line;
  }

  if (const auto* path = std::get_if<PathSource>(&*dependency.source)) {
    if (path->path.empty()) {
      return fail("path source for " + ticked(dependency.name) + " has an empty path", {},
                  exit_usage);
    }
    return key + " = { path = " + quote_toml_string(path->path) + end;
  }

  const auto& url = std::get<UrlSource>(*dependency.source);
  if (url.url.empty()) {
    return fail("url source for " + ticked(dependency.name) + " has an empty URL", {}, exit_usage);
  }
  if (!is_hex(url.sha256, 64)) {
    return fail("`sha256` for " + ticked(dependency.name) + " must be 64 hexadecimal characters",
                {}, exit_usage);
  }
  return key + " = { url = " + quote_toml_string(url.url) +
         ", sha256 = " + quote_toml_string(ascii_lower(url.sha256)) + end;
}

Result<toml::table> parse_toml_or_fail(std::string_view toml_text) {
  try {
    return toml::parse(toml_text);
  } catch (const toml::parse_error& error) {
    std::string what(error.description());
    std::replace(what.begin(), what.end(), '\n', ' ');
    if (!what.empty() && what[0] == 'E') what[0] = 'e';
    return fail("invalid TOML: " + what, {}, exit_usage);
  }
}

// ----------------------------------------------------------------- structural TOML scanner

struct Statement {
  enum class Kind { table_header, key_value };
  Kind kind = Kind::key_value;
  // For table_header: the header's key path. For key_value: the enclosing table header's path.
  std::vector<std::string> path;
  // For key_value only: the key path on the left-hand side of `=`.
  std::vector<std::string> keys;
  bool is_array_table = false;
  std::size_t line_start = 0;
  std::size_t line_end = 0; // offset right after the terminating '\n', or EOF
};

void skip_hspace(std::string_view text, std::size_t& pos) {
  while (pos < text.size() && (text[pos] == ' ' || text[pos] == '\t')) ++pos;
}

std::size_t advance_to_line_end(std::string_view text, std::size_t pos) {
  while (pos < text.size() && text[pos] != '\n') ++pos;
  if (pos < text.size()) ++pos;
  return pos;
}

void append_utf8(std::string& out, std::uint32_t cp) {
  if (cp <= 0x7f) {
    out += static_cast<char>(cp);
  } else if (cp <= 0x7ff) {
    out += static_cast<char>(0xc0 | (cp >> 6));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  } else if (cp <= 0xffff) {
    out += static_cast<char>(0xe0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  } else if (cp <= 0x10ffff) {
    out += static_cast<char>(0xf0 | (cp >> 18));
    out += static_cast<char>(0x80 | ((cp >> 12) & 0x3f));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3f));
    out += static_cast<char>(0x80 | (cp & 0x3f));
  }
}

std::uint32_t parse_hex_digits(std::string_view text, std::size_t& pos, std::size_t count) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < count && pos < text.size(); ++i, ++pos) {
    const char c = text[pos];
    value <<= 4;
    if (c >= '0' && c <= '9') {
      value |= static_cast<std::uint32_t>(c - '0');
    } else if (c >= 'a' && c <= 'f') {
      value |= static_cast<std::uint32_t>(c - 'a' + 10);
    } else if (c >= 'A' && c <= 'F') {
      value |= static_cast<std::uint32_t>(c - 'A' + 10);
    }
  }
  return value;
}

std::string decode_basic_key(std::string_view text, std::size_t& pos) {
  std::string out;
  ++pos; // opening '"'
  while (pos < text.size()) {
    const char c = text[pos++];
    if (c == '"') break;
    if (c == '\\' && pos < text.size()) {
      const char esc = text[pos++];
      switch (esc) {
        case 'b':
          out += '\b';
          break;
        case 't':
          out += '\t';
          break;
        case 'n':
          out += '\n';
          break;
        case 'f':
          out += '\f';
          break;
        case 'r':
          out += '\r';
          break;
        case '"':
          out += '"';
          break;
        case '\\':
          out += '\\';
          break;
        case 'u':
          append_utf8(out, parse_hex_digits(text, pos, 4));
          break;
        case 'U':
          append_utf8(out, parse_hex_digits(text, pos, 8));
          break;
        default:
          out += esc;
          break;
      }
    } else {
      out += c;
    }
  }
  return out;
}

std::string decode_literal_key(std::string_view text, std::size_t& pos) {
  ++pos; // opening '\''
  const std::size_t start = pos;
  while (pos < text.size() && text[pos] != '\'') ++pos;
  const std::string out(text.substr(start, pos - start));
  if (pos < text.size()) ++pos; // closing '\''
  return out;
}

std::string decode_key_part(std::string_view text, std::size_t& pos) {
  skip_hspace(text, pos);
  if (pos >= text.size()) return {};
  if (text[pos] == '"') return decode_basic_key(text, pos);
  if (text[pos] == '\'') return decode_literal_key(text, pos);
  const std::size_t start = pos;
  while (pos < text.size() && is_bare_key_char(text[pos])) ++pos;
  return std::string(text.substr(start, pos - start));
}

std::vector<std::string> parse_key_path(std::string_view text, std::size_t& pos) {
  std::vector<std::string> parts;
  skip_hspace(text, pos);
  if (pos >= text.size()) return parts;
  parts.push_back(decode_key_part(text, pos));
  while (pos < text.size()) {
    skip_hspace(text, pos);
    if (pos < text.size() && text[pos] == '.') {
      ++pos;
      parts.push_back(decode_key_part(text, pos));
    } else {
      break;
    }
  }
  return parts;
}

void scan_multiline_basic_string(std::string_view text, std::size_t& pos) {
  pos += 3; // opening """
  while (pos < text.size()) {
    if (text[pos] == '\\') {
      pos += (pos + 1 < text.size()) ? 2 : 1;
    } else if (text[pos] == '"') {
      std::size_t count = 0;
      while (pos + count < text.size() && text[pos + count] == '"') ++count;
      if (count >= 3) {
        pos += std::min<std::size_t>(count, 5);
        return;
      }
      pos += count;
    } else {
      ++pos;
    }
  }
}

void scan_multiline_literal_string(std::string_view text, std::size_t& pos) {
  pos += 3; // opening '''
  while (pos < text.size()) {
    if (text[pos] == '\'') {
      std::size_t count = 0;
      while (pos + count < text.size() && text[pos + count] == '\'') ++count;
      if (count >= 3) {
        pos += std::min<std::size_t>(count, 5);
        return;
      }
      pos += count;
    } else {
      ++pos;
    }
  }
}

void scan_basic_string(std::string_view text, std::size_t& pos) {
  ++pos; // opening '"'
  while (pos < text.size()) {
    if (text[pos] == '\\') {
      pos += (pos + 1 < text.size()) ? 2 : 1;
    } else if (text[pos] == '"') {
      ++pos;
      return;
    } else {
      ++pos;
    }
  }
}

void scan_literal_string(std::string_view text, std::size_t& pos) {
  ++pos; // opening '\''
  while (pos < text.size()) {
    if (text[pos] == '\'') {
      ++pos;
      return;
    }
    ++pos;
  }
}

// Scans valid TOML into its table headers and key-value statements with exact byte ranges.
std::vector<Statement> scan_statements(std::string_view text) {
  std::vector<Statement> statements;
  std::vector<std::string> current_section;
  std::size_t pos = 0;
  if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xef &&
      static_cast<unsigned char>(text[1]) == 0xbb && static_cast<unsigned char>(text[2]) == 0xbf) {
    pos = 3;
  }

  while (pos < text.size()) {
    const std::size_t line_start = pos;
    skip_hspace(text, pos);
    if (pos >= text.size() || text[pos] == '\r' || text[pos] == '\n' || text[pos] == '#') {
      pos = advance_to_line_end(text, pos);
      continue;
    }

    if (text[pos] == '[') {
      const bool is_array = pos + 1 < text.size() && text[pos + 1] == '[';
      pos += is_array ? 2 : 1;
      std::vector<std::string> path = parse_key_path(text, pos);
      pos = advance_to_line_end(text, pos);
      current_section = path;
      statements.push_back(
          Statement{Statement::Kind::table_header, std::move(path), {}, is_array, line_start, pos});
      continue;
    }

    std::vector<std::string> keys = parse_key_path(text, pos);
    skip_hspace(text, pos);
    if (pos < text.size() && text[pos] == '=') ++pos;

    int depth = 0;
    while (pos < text.size()) {
      const char c = text[pos];
      if (c == '\n') {
        ++pos;
        if (depth == 0) break;
      } else if (c == '#') {
        while (pos < text.size() && text[pos] != '\n') ++pos;
      } else if (c == '"') {
        if (text.substr(pos, 3) == "\"\"\"") {
          scan_multiline_basic_string(text, pos);
        } else {
          scan_basic_string(text, pos);
        }
      } else if (c == '\'') {
        if (text.substr(pos, 3) == "'''") {
          scan_multiline_literal_string(text, pos);
        } else {
          scan_literal_string(text, pos);
        }
      } else if (c == '[' || c == '{') {
        ++depth;
        ++pos;
      } else if (c == ']' || c == '}') {
        if (depth > 0) --depth;
        ++pos;
      } else {
        ++pos;
      }
    }

    statements.push_back(
        Statement{Statement::Kind::key_value, current_section, std::move(keys), false, line_start,
                  pos});
  }
  return statements;
}

bool table_contains(const toml::table& root, std::string_view table_name, std::string_view key) {
  const toml::node* node = root.get(table_name);
  if (!node || !node->is_table()) return false;
  return node->as_table()->contains(key);
}

} // namespace

namespace {

// The manifest text with `entry_line`, the entry of `name`, at the end of its table.
Result<std::string> with_entry(std::string_view toml_text, bool dev, std::string_view name,
                               const Result<std::string>& entry_line) {
  if (!entry_line) return std::unexpected(entry_line.error());

  const auto root = parse_toml_or_fail(toml_text);
  if (!root) return std::unexpected(root.error());

  const std::string target = dev ? "dev-dependencies" : "dependencies";
  for (const std::string_view table_name : {"dependencies", "dev-dependencies"}) {
    if (table_contains(*root, table_name, name)) {
      return fail("dependency " + ticked(name) + " is already in [" +
                      std::string(table_name) + "]",
                  "edit " + std::string(names::manifest) + " to change it", exit_usage);
    }
  }

  const auto cannot_edit = [&]() {
    return fail("cannot add to [" + target + "] in " + std::string(names::manifest) +
                    ": it is not written as a [" + target + "] table",
                "add to [" + target + "] by hand: " + *entry_line, exit_usage);
  };

  if (const toml::node* existing = root->get(target); existing && !existing->is_table()) {
    return cannot_edit();
  }

  const std::vector<Statement> statements = scan_statements(toml_text);
  for (const Statement& stmt : statements) {
    if (stmt.kind == Statement::Kind::key_value && stmt.path.empty() && !stmt.keys.empty() &&
        stmt.keys[0] == target) {
      return cannot_edit();
    }
  }

  const std::string_view nl = detect_newline(toml_text);
  for (std::size_t i = 0; i < statements.size(); ++i) {
    const Statement& stmt = statements[i];
    if (stmt.kind == Statement::Kind::table_header && !stmt.is_array_table &&
        stmt.path.size() == 1 && stmt.path[0] == target) {
      std::size_t insert_pos = stmt.line_end;
      for (std::size_t j = i + 1; j < statements.size(); ++j) {
        if (statements[j].kind == Statement::Kind::table_header) break;
        insert_pos = statements[j].line_end;
      }
      std::string out(toml_text.substr(0, insert_pos));
      if (insert_pos > 0 && toml_text[insert_pos - 1] != '\n') out.append(nl);
      out.append(*entry_line);
      out.append(nl);
      out.append(toml_text.substr(insert_pos));
      return out;
    }
  }

  // The target table header is absent (missing altogether, or only sub-tables exist).
  std::string out(toml_text);
  if (!out.empty()) {
    if (out.back() != '\n') {
      out.append(nl);
      out.append(nl);
    } else if (!(out.ends_with("\n\n") || out.ends_with("\r\n\r\n"))) {
      out.append(nl);
    }
  }
  out.append("[").append(target).append("]").append(nl);
  out.append(*entry_line).append(nl);
  return out;
}

// A table of an inline one is inline too.
void set_inline(toml::table& table) {
  table.is_inline(true);
  for (auto&& [key, value] : table) {
    if (toml::table* inner = value.as_table()) set_inline(*inner);
  }
}

} // namespace

Result<std::string> with_dependency(std::string_view toml_text, bool dev,
                                    const Dependency& dependency) {
  return with_entry(toml_text, dev, dependency.name, format_dependency(dependency));
}

Result<std::string> with_machine_library(std::string_view toml_text, const Unbuilt& library) {
  std::string line = format_key(library.name) + " = { from-machine = true";
  if (!library.pkg_config.empty()) {
    line += ", pkg-config = [";
    for (const std::string& module : library.pkg_config) {
      line += (line.ends_with('[') ? "" : ", ") + quote_toml_string(module);
    }
    line += "]";
  }
  return with_entry(toml_text, library.dev, library.name, line + entry_end(library.only));
}

Result<std::optional<std::string>> with_settings_of(std::string_view toml_text, const Dependency& dependency,
                                                    bool dev, std::string_view other_text) {
  const auto root = parse_toml_or_fail(other_text);
  if (!root) return std::unexpected(root.error());
  std::string settings;
  for (const std::string_view table_name : {"dependencies", "dev-dependencies"}) {
    const toml::table* table = root->get_as<toml::table>(table_name);
    const toml::table* entry = table == nullptr ? nullptr : table->get_as<toml::table>(dependency.name);
    if (entry == nullptr) continue;
    for (auto&& [key, value] : *entry) {
      if (key == "version" || key == "profiles" || key == "systems") continue; // which builds have it is each one's
      std::ostringstream text;
      toml::table one;
      one.insert(key, value);
      one.is_inline(true);
      if (toml::table* inner = one.begin()->second.as_table()) set_inline(*inner);
      // `{ key = value }`, with the quotes that mud writes.
      text << toml::toml_formatter{one, toml::toml_formatter::default_flags &
                                            ~toml::format_flags::allow_literal_strings};
      const std::string inside = text.str();
      settings += ", " + inside.substr(2, inside.size() - 4);
    }
  }
  if (settings.empty()) return std::nullopt;
  return with_entry(toml_text, dev, dependency.name,
                    format_key(dependency.name) + " = { version = " +
                        quote_toml_string(dependency.version.empty() ? "*" : dependency.version) + settings +
                        entry_end(dependency.only));
}

Result<std::string> without_dependency(std::string_view toml_text, std::string_view name) {
  const auto root = parse_toml_or_fail(toml_text);
  if (!root) return std::unexpected(root.error());

  const bool in_deps = table_contains(*root, "dependencies", name);
  const bool in_dev = table_contains(*root, "dev-dependencies", name);
  if (!in_deps && !in_dev) {
    return fail(ticked(name) + " is not a dependency", {}, exit_usage);
  }
  if (in_deps && in_dev) {
    return fail("dependency " + ticked(name) + " is in both [dependencies] and [dev-dependencies]",
                "edit " + std::string(names::manifest) + " by hand", exit_usage);
  }

  const std::string target = in_deps ? "dependencies" : "dev-dependencies";
  const auto edit_by_hand = [&]() {
    return fail("cannot remove " + ticked(name) + " from [" + target + "] automatically",
                "edit " + std::string(names::manifest) + " by hand", exit_usage);
  };

  const std::vector<Statement> statements = scan_statements(toml_text);
  std::vector<std::pair<std::size_t, std::size_t>> ranges;
  bool found_kv = false;
  bool found_table = false;

  for (std::size_t i = 0; i < statements.size(); ++i) {
    const Statement& stmt = statements[i];
    if (stmt.kind == Statement::Kind::key_value) {
      if (stmt.path.empty() && !stmt.keys.empty() && stmt.keys[0] == target) {
        if (stmt.keys.size() == 1 || (stmt.keys.size() >= 2 && stmt.keys[1] == name)) {
          return edit_by_hand();
        }
      } else if (stmt.path.size() == 1 && stmt.path[0] == target && !stmt.keys.empty() &&
                 stmt.keys[0] == name) {
        if (stmt.keys.size() != 1) return edit_by_hand();
        found_kv = true;
        ranges.emplace_back(stmt.line_start, stmt.line_end);
      }
    } else if (stmt.path.size() >= 2 && stmt.path[0] == target && stmt.path[1] == name) {
      if (stmt.is_array_table) return edit_by_hand();
      found_table = true;
      // The entry ends with the last line of its last table: a comment after that belongs to what
      // follows, or is the user's own. The empty lines between go with the entry.
      std::size_t end_pos = stmt.line_end;
      for (std::size_t j = i + 1; j < statements.size(); ++j) {
        const Statement& next = statements[j];
        if (next.kind == Statement::Kind::table_header &&
            !(next.path.size() >= 2 && next.path[0] == target && next.path[1] == name)) {
          break;
        }
        end_pos = next.line_end;
      }
      while (end_pos < toml_text.size()) {
        const std::size_t line_end = advance_to_line_end(toml_text, end_pos);
        if (toml_text.substr(end_pos, line_end - end_pos).find_first_not_of(" \t\r\n") !=
            std::string_view::npos) {
          break;
        }
        end_pos = line_end;
      }
      ranges.emplace_back(stmt.line_start, end_pos);
    }
  }

  if (ranges.empty() || (found_kv && found_table)) return edit_by_hand();

  std::sort(ranges.begin(), ranges.end());
  std::string out;
  out.reserve(toml_text.size());
  std::size_t cursor = 0;
  for (const auto& [begin, end] : ranges) {
    if (begin > cursor) out.append(toml_text.substr(cursor, begin - cursor));
    if (end > cursor) cursor = end;
  }
  if (cursor < toml_text.size()) out.append(toml_text.substr(cursor));
  return out;
}

// The byte offset of toml++'s (line, column), both counted from 1, the column in code points.
std::size_t byte_offset(std::string_view text, std::size_t line, std::size_t column) {
  std::size_t pos = 0;
  for (std::size_t l = 1; l < line && pos < text.size(); ++l) {
    const std::size_t newline = text.find('\n', pos);
    pos = newline == std::string_view::npos ? text.size() : newline + 1;
  }
  for (std::size_t c = 1; c < column && pos < text.size(); ++c) {
    ++pos; // the lead byte, then its continuation bytes
    while (pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80) ++pos;
  }
  return pos;
}

Result<std::string> without_machine_entries(std::string_view toml_text, std::string_view key,
                                            const std::vector<std::string>& names) {
  const auto root = parse_toml_or_fail(toml_text);
  if (!root) return std::unexpected(root.error());
  const toml::node* node = root->at_path("cmake").as_table()
                               ? root->at_path("cmake").as_table()->get(key)
                               : nullptr;
  if (node == nullptr || !node->is_array()) return std::string(toml_text);

  // The byte ranges of the elements to remove, each with the comma that separates it.
  std::vector<std::pair<std::size_t, std::size_t>> ranges;
  for (const toml::node& element : *node->as_array()) {
    const auto* item = element.as_string();
    if (item == nullptr ||
        std::find(names.begin(), names.end(), item->get()) == names.end()) {
      continue;
    }
    const toml::source_region& at = element.source();
    std::size_t begin = byte_offset(toml_text, at.begin.line, at.begin.column);
    std::size_t end = byte_offset(toml_text, at.end.line, at.end.column);
    if (begin >= end || end > toml_text.size() ||
        (toml_text[begin] != '"' && toml_text[begin] != '\'')) {
      return fail("cannot remove " + ticked(item->get()) + " from `cmake." + std::string(key) +
                      "` automatically",
                  "edit " + std::string(names::manifest) + " by hand", exit_usage);
    }
    std::size_t after = end;
    skip_hspace(toml_text, after);
    if (after < toml_text.size() && toml_text[after] == ',') {
      end = after + 1;
      skip_hspace(toml_text, end);
    } else {
      // The last element: the comma before it goes, when it is on the same line.
      std::size_t before = begin;
      while (before > 0 && (toml_text[before - 1] == ' ' || toml_text[before - 1] == '\t')) {
        --before;
      }
      if (before > 0 && toml_text[before - 1] == ',') begin = before - 1;
    }
    // An element alone on its line takes the line with it.
    const std::size_t line_start = begin == 0 ? std::string_view::npos
                                              : toml_text.rfind('\n', begin - 1);
    const std::size_t first = line_start == std::string_view::npos ? 0 : line_start + 1;
    std::size_t rest = end;
    skip_hspace(toml_text, rest);
    const bool blank_before =
        toml_text.substr(first, begin - first).find_first_not_of(" \t") == std::string_view::npos;
    if (blank_before && first > 0 && rest < toml_text.size() &&
        (toml_text[rest] == '\n' || toml_text[rest] == '\r')) {
      begin = first;
      end = toml_text.find('\n', rest) + 1;
    }
    ranges.emplace_back(begin, end);
  }
  std::sort(ranges.begin(), ranges.end());
  std::string out;
  std::size_t cursor = 0;
  for (const auto& [begin, end] : ranges) {
    if (begin > cursor) out.append(toml_text.substr(cursor, begin - cursor));
    cursor = std::max(cursor, end);
  }
  if (cursor < toml_text.size()) out.append(toml_text.substr(cursor));
  if (auto checked = parse_toml_or_fail(out); !checked) {
    return fail("cannot remove entries from `cmake." + std::string(key) + "` automatically",
                "edit " + std::string(names::manifest) + " by hand", exit_usage);
  }
  return out;
}

Result<std::string> with_machine_entries(std::string_view toml_text, std::string_view key,
                                         const std::vector<std::string>& names) {
  std::string out(toml_text);
  const auto by_hand = [&](const std::string& name) {
    return fail("cannot add " + ticked(name) + " to `cmake." + std::string(key) +
                    "` automatically",
                "edit " + std::string(names::manifest) + " by hand", exit_usage);
  };
  for (const std::string& name : names) {
    const auto root = parse_toml_or_fail(out);
    if (!root) return std::unexpected(root.error());
    const toml::table* cmake = root->at_path("cmake").as_table();
    if (cmake == nullptr) return by_hand(name);
    const auto offset = [&](const toml::source_position& at) {
      return byte_offset(out, at.line, at.column);
    };
    const toml::node* node = cmake->get(key);
    if (node == nullptr) {
      // Below the table's header.
      const std::size_t header = offset(cmake->source().begin);
      if (cmake->is_inline() || !std::string_view(out).substr(header).starts_with('[')) {
        return by_hand(name);
      }
      const std::string newline(detect_newline(out));
      std::size_t line = out.find('\n', header);
      if (line == std::string::npos) {
        out += newline;
        line = out.size() - 1;
      }
      out.insert(line + 1, std::string(key) + " = [" + quote_toml_string(name) + "]" + newline);
    } else if (const toml::array* array = node->as_array()) {
      std::optional<std::size_t> before, after;
      bool there = false;
      for (const toml::node& element : *array) {
        const auto* item = element.as_string();
        if (item == nullptr) return by_hand(name);
        there = there || item->get() == name;
        after = offset(element.source().end);
        if (!before && item->get() > name) before = offset(element.source().begin);
      }
      if (there) continue;
      if (before) {
        out.insert(*before, quote_toml_string(name) + ", ");
      } else if (after) {
        out.insert(*after, ", " + quote_toml_string(name));
      } else {
        out.insert(offset(node->source().begin) + 1, quote_toml_string(name));
      }
    } else {
      return by_hand(name);
    }
    if (!parse_toml_or_fail(out)) return by_hand(name);
  }
  return out;
}

} // namespace mud
