#include "model/templates.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <set>

#include "model/source_kind.hpp"
#include "util/names.hpp"
#include "util/suggest.hpp"

namespace mud {
namespace {

bool is_name_letter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
         std::string_view("/_.+-").find(c) != std::string_view::npos;
}

// The names between `open` and `close` in `text`, as CMake reads them.
std::set<std::string> names_between(std::string_view text, std::string_view open, char close) {
  std::set<std::string> names;
  for (std::size_t at = text.find(open); at != std::string_view::npos; at = text.find(open, at)) {
    at += open.size();
    std::size_t end = at;
    while (end < text.size() && is_name_letter(text[end])) ++end;
    if (end == at || end == text.size() || text[end] != close) continue;
    names.emplace(text.substr(at, end - at));
    at = end + 1;
  }
  return names;
}

std::string lowered(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
  });
  return out;
}

// The value of a name that stands for something of [package]. CMake has each under the name of the
// project too, which mud.toml writes in lower case: `@Game_VERSION_MAJOR@`.
std::optional<std::string> package_value(std::string_view name, const Manifest& manifest) {
  if (name == "MUD_PACKAGE_NAME") return manifest.name;
  if (name == "MUD_PACKAGE_VERSION") return manifest.version;
  if (name == "PROJECT_NAME" || name == "CMAKE_PROJECT_NAME") return manifest.name;
  const std::string own = manifest.name + "_VERSION";
  std::string_view part;
  if (name.starts_with("PROJECT_VERSION")) {
    part = name.substr(std::string_view("PROJECT_VERSION").size());
  } else if (name.starts_with("CMAKE_PROJECT_VERSION")) {
    part = name.substr(std::string_view("CMAKE_PROJECT_VERSION").size());
  } else if (name.size() >= own.size() && lowered(name.substr(0, own.size())) == lowered(own)) {
    part = name.substr(own.size());
  } else {
    return std::nullopt;
  }
  // As project() has it: three numbers.
  const std::string version = manifest.version.substr(0, manifest.version.find_first_of("-+"));
  const std::size_t minor = version.find('.') + 1;
  const std::size_t patch = version.find('.', minor) + 1;
  if (part.empty()) return version;
  if (part == "_MAJOR") return version.substr(0, minor - 1);
  if (part == "_MINOR") return version.substr(minor, patch - 1 - minor);
  if (part == "_PATCH") return version.substr(patch);
  if (part == "_TWEAK") return std::string();
  return std::nullopt;
}

bool is_known(const std::string& name, const Manifest& manifest) {
  return name == commit_name || name == "MUD_PROFILE" || name.starts_with("CMAKE_") ||
         manifest.cmake_options.contains(name) || package_value(name, manifest);
}

// The name that one without a value was meant to be: a slip of the pen, or the end of it, as people
// write `@VERSION@` and `@COMMIT@`. Else empty.
std::string_view meant_name(std::string_view name) {
  constexpr std::array<std::string_view, 7> given = {
      "PROJECT_VERSION",       "PROJECT_NAME",          "GIT_COMMIT",         "PROJECT_VERSION_MAJOR",
      "PROJECT_VERSION_MINOR", "PROJECT_VERSION_PATCH", "MUD_PACKAGE_VERSION"};
  const auto ends = std::ranges::find_if(
      given, [&](std::string_view one) { return one.ends_with("_" + std::string(name)); });
  return ends != given.end() ? *ends : closest(name, given);
}

} // namespace

bool Template::has_commit() const { return std::ranges::binary_search(names, commit_name); }

bool is_template_name(std::string_view file) {
  if (!file.ends_with(".in")) return false;
  const std::string_view output = file.substr(0, file.size() - 3);
  return is_header(output) || source_kind(output) != SourceKind::none;
}

Template read_template(std::string file, std::string_view text, const Manifest& manifest) {
  Template out{std::move(file)};
  for (const std::string_view line : {"#cmakedefine", "#mesondefine"}) {
    if (text.find(line) != std::string_view::npos) out.unfillable = line;
  }
  std::set<std::string> names = names_between(text, "@", '@');
  // `${NAME}` is CMake's other form. It is the text's own unless it holds a name that mud knows.
  std::set<std::string> braced = names_between(text, "${", '}');
  out.braces = std::ranges::any_of(
      braced, [&](const std::string& name) { return is_known(name, manifest); });
  if (out.braces) names.merge(braced);
  out.names.assign(names.begin(), names.end());
  return out;
}

Result<void> check_template(const Template& one, const Manifest& manifest) {
  const std::string script(names::default_script);
  const std::string line = "`configure_file(\"${MUD_PROJECT_DIR}/" + one.file +
                           "\" \"${CMAKE_CURRENT_BINARY_DIR}/" +
                           one.output().substr(one.output().rfind('/') + 1) + "\")`";
  if (!one.unfillable.empty()) {
    return fail("`" + one.file + "` has `" + one.unfillable + "`, which " +
                    std::string(names::tool) + " does not fill in",
                "it asks for a check that only " + script + " can make: fill the file in there, with " +
                    line + " after the check",
                exit_usage);
  }
  for (const std::string& name : one.names) {
    if (is_known(name, manifest)) continue;
    const std::string_view meant = meant_name(name);
    return fail("`" + one.file + "` has `@" + name + "@`, and nothing gives it a value",
                (meant.empty() ? "" : "did you mean `@" + std::string(meant) + "@`? If not, ") + "give it one in " + std::string(names::manifest) + ", as in `options = { " + name +
                    " = \"...\" }` under [cmake], or fill the file in with " + script + ": " + line,
                exit_usage);
  }
  return {};
}

std::map<std::string, std::string> template_values(const Template& one, const Manifest& manifest) {
  std::map<std::string, std::string> out;
  for (const std::string& name : one.names) {
    // An option of that name is the user's word.
    if (manifest.cmake_options.contains(name)) continue;
    if (auto value = package_value(name, manifest)) out.emplace(name, std::move(*value));
  }
  return out;
}

} // namespace mud
