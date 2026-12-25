#include "util/cmake_text.hpp"

namespace mud {

std::string cmake_escaped(std::string_view text) {
  std::string out;
  for (const char c : text) {
    switch (c) {
    case '\\': out += "\\\\"; break;
    case '"': out += "\\\""; break;
    case '$': out += "\\$"; break;
    case '\n': out += "\\n"; break;
    case '\r': out += "\\r"; break;
    case '\t': out += "\\t"; break;
    default: out += c;
    }
  }
  return out;
}

std::string cmake_escaped_item(std::string_view text) {
  std::string out;
  for (const char c : cmake_escaped(text)) {
    if (c == ';') out += '\\';
    out += c;
  }
  return out;
}

std::string cmake_escaped_in_expression(std::string_view text) {
  std::string out;
  for (const char c : cmake_escaped_item(text)) {
    if (c == '>') {
      out += "$<ANGLE-R>";
    } else {
      out += c;
    }
  }
  return out;
}

std::string cmake_escaped_for_install(std::string_view text) {
  return cmake_escaped(cmake_escaped(text));
}

std::string cmake_quoted(std::string_view text) { return '"' + cmake_escaped(text) + '"'; }

std::string cmake_quoted_item(std::string_view text) {
  return '"' + cmake_escaped_item(text) + '"';
}

bool cmake_drops_definition(std::string_view define) {
  return define.find('#') != std::string_view::npos;
}

std::string cmake_escaped_definition(std::string_view define) {
  // Whoever compiles with the definition knows whether that is cl, which has two rules of its own.
  const std::string cl = "$<OR:$<C_COMPILER_ID:MSVC>,$<CXX_COMPILER_ID:MSVC>>";
  const bool option = cmake_drops_definition(define);
  bool named = false; // past the `=` after the name
  std::string out = option ? "-D" : "";
  for (const char c : cmake_escaped_item(define)) {
    if (c == '=' && option && !named) {
      // cl makes the first `#` of a definition a `=`, one in the value too: it gets one to make.
      out += "$<IF:" + cl + ",#,=>";
      named = true;
      continue;
    }
    out += c;
    // cl reads `%%` as `%`, and refuses one alone.
    if (c == '%') out += "$<" + cl + ":%>";
  }
  return out;
}

std::string cmake_definitions(std::string_view target, std::string_view scope,
                              const std::vector<std::string>& defines, std::string_view indent) {
  std::string definitions;
  std::string options;
  for (const std::string& define : defines) {
    (cmake_drops_definition(define) ? options : definitions) +=
        " \"" + cmake_escaped_definition(define) + '"';
  }
  std::string out;
  const auto command = [&](std::string_view name, const std::string& items) {
    if (items.empty()) return;
    out += std::string(indent) + std::string(name) + '(' + std::string(target) + ' ' +
           std::string(scope) + items + ")\n";
  };
  command("target_compile_definitions", definitions);
  command("target_compile_options", options);
  return out;
}

std::string pc_word(std::string_view word) {
  std::string out;
  for (const char c : word) {
    if (std::string_view(" \t\"'\\#()").find(c) != std::string_view::npos) out += '\\';
    if (c == '$') out += '$';
    out += c;
  }
  return out;
}

} // namespace mud
