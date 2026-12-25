// Target discovery by probe project.
// See docs/contracts/interception.md, "Target discovery".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

#include "intercept/intercept.hpp"
#include "util/cmake_reader.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ascii_lower(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

std::string ascii_upper(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    if (c >= 'a' && c <= 'z') {
      out.push_back(static_cast<char>(c - 'a' + 'A'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

std::string cmake_quoted(std::string_view text) {
  std::string out = "\"";
  for (const char ch : text) {
    if (ch == '\\' || ch == '"' || ch == '$') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
  out.push_back('"');
  return out;
}

fs::path normalize_path(const fs::path& path) {
  if (path.empty()) {
    return {};
  }
  fs::path out = path.lexically_normal();
  while (out.has_relative_path() && !out.parent_path().empty() &&
         (out.filename().empty() || out.filename() == ".")) {
    out = out.parent_path();
  }
  return out;
}

fs::path resolve_path(const fs::path& path) {
  if (path.empty()) {
    return {};
  }
  std::error_code error;
  fs::path resolved = fs::canonical(path, error);
  if (error) {
    error.clear();
    resolved = fs::weakly_canonical(path, error);
    if (error) {
      resolved = path.lexically_normal();
    }
  }
  return normalize_path(resolved);
}

bool is_within(const fs::path& path, const fs::path& root) {
  if (path.empty() || root.empty()) {
    return false;
  }
  auto pit = path.begin();
  auto rit = root.begin();
  for (; rit != root.end(); ++rit, ++pit) {
    if (pit == path.end() || *pit != *rit) {
      return false;
    }
  }
  return true;
}

bool is_valid_target_candidate(std::string_view name) {
  if (name.empty() || name.find('$') != std::string_view::npos) {
    return false;
  }
  for (const char ch : name) {
    const auto c = static_cast<unsigned char>(ch);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.' || c == '+' ||
                    c == ':';
    if (!ok) {
      return false;
    }
  }
  return name.front() != ':' && name.back() != ':';
}

bool is_cmake_ident_start(char ch) {
  const auto c = static_cast<unsigned char>(ch);
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool is_cmake_ident_char(char ch) {
  const auto c = static_cast<unsigned char>(ch);
  return is_cmake_ident_start(ch) || (c >= '0' && c <= '9');
}

// If `text[pos]` begins a CMake bracket sequence `[=*[`, returns the index right after the
// matching closing `]=*]` (or `text.size()` if unterminated). Otherwise returns `npos`.
std::size_t consume_cmake_bracket(std::string_view text, std::size_t pos) {
  if (pos >= text.size() || text[pos] != '[') {
    return std::string_view::npos;
  }
  std::size_t eq = pos + 1;
  while (eq < text.size() && text[eq] == '=') {
    ++eq;
  }
  if (eq >= text.size() || text[eq] != '[') {
    return std::string_view::npos;
  }
  const std::size_t eq_count = eq - (pos + 1);
  std::string closing = "]";
  closing.append(eq_count, '=');
  closing.push_back(']');
  const std::size_t end = text.find(closing, eq + 1);
  if (end == std::string_view::npos) {
    return text.size();
  }
  return end + closing.size();
}

std::size_t skip_cmake_comment(std::string_view text, std::size_t pos) {
  if (pos + 1 < text.size() && text[pos + 1] == '[') {
    if (const std::size_t end = consume_cmake_bracket(text, pos + 1);
        end != std::string_view::npos) {
      return end;
    }
  }
  const std::size_t nl = text.find('\n', pos);
  return nl == std::string_view::npos ? text.size() : nl + 1;
}

void collect_namespaced_candidates(std::string_view arg, std::set<std::string>& out) {
  std::size_t begin = 0;
  while (begin <= arg.size()) {
    const std::size_t semi = arg.find(';', begin);
    const std::size_t end = semi == std::string_view::npos ? arg.size() : semi;
    const std::string_view part = arg.substr(begin, end - begin);
    if (part.find("::") != std::string_view::npos && is_valid_target_candidate(part)) {
      out.emplace(part);
    }
    if (semi == std::string_view::npos) {
      break;
    }
    begin = semi + 1;
  }
}

// Scans a CMake script for target names defined via `add_library(<name> ALIAS ...)`,
// `add_executable(<name> ALIAS ...)`, `INTERFACE IMPORTED`, or namespaced `ns::target` tokens.
void scan_cmake_for_target_candidates(std::string_view text, std::set<std::string>& out) {
  std::size_t i = 0;
  while (i < text.size()) {
    const char ch = text[i];
    if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
      ++i;
      continue;
    }
    if (ch == '#') {
      i = skip_cmake_comment(text, i);
      continue;
    }
    if (ch == '"') {
      ++i;
      while (i < text.size() && text[i] != '"') {
        if (text[i] == '\\' && i + 1 < text.size()) {
          i += 2;
        } else {
          ++i;
        }
      }
      if (i < text.size()) {
        ++i;
      }
      continue;
    }
    if (ch == '[') {
      if (const std::size_t end = consume_cmake_bracket(text, i);
          end != std::string_view::npos) {
        i = end;
        continue;
      }
    }
    if (!is_cmake_ident_start(ch)) {
      ++i;
      continue;
    }
    const std::size_t cmd_start = i;
    while (i < text.size() && is_cmake_ident_char(text[i])) {
      ++i;
    }
    const std::string_view cmd = text.substr(cmd_start, i - cmd_start);
    std::size_t j = i;
    while (j < text.size() && (text[j] == ' ' || text[j] == '\t')) {
      ++j;
    }
    if (j >= text.size() || text[j] != '(') {
      continue;
    }
    i = j + 1;

    std::vector<std::string> args;
    int depth = 1;
    while (i < text.size() && depth > 0) {
      const char c = text[i];
      if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
        ++i;
        continue;
      }
      if (c == '#') {
        i = skip_cmake_comment(text, i);
        continue;
      }
      if (c == '(') {
        ++depth;
        ++i;
        continue;
      }
      if (c == ')') {
        --depth;
        ++i;
        continue;
      }
      if (c == '"') {
        ++i;
        std::string val;
        while (i < text.size() && text[i] != '"') {
          if (text[i] == '\\' && i + 1 < text.size()) {
            val.push_back(text[i + 1]);
            i += 2;
          } else {
            val.push_back(text[i]);
            ++i;
          }
        }
        if (i < text.size()) {
          ++i;
        }
        if (depth == 1) {
          args.push_back(std::move(val));
        } else {
          collect_namespaced_candidates(val, out);
        }
        continue;
      }
      if (c == '[') {
        if (const std::size_t end = consume_cmake_bracket(text, i);
            end != std::string_view::npos) {
          i = end;
          continue;
        }
      }
      std::string val;
      while (i < text.size()) {
        const char u = text[i];
        if (u == ' ' || u == '\t' || u == '\r' || u == '\n' || u == '(' || u == ')' ||
            u == '#' || u == '"') {
          break;
        }
        if (u == '\\' && i + 1 < text.size()) {
          val.push_back(text[i + 1]);
          i += 2;
        } else {
          val.push_back(u);
          ++i;
        }
      }
      if (!val.empty()) {
        if (depth == 1) {
          args.push_back(std::move(val));
        } else {
          collect_namespaced_candidates(val, out);
        }
      }
    }

    const std::string cmd_lower = ascii_lower(cmd);
    if ((cmd_lower == "add_library" || cmd_lower == "add_executable") && args.size() >= 2) {
      if (is_valid_target_candidate(args[0])) {
        out.insert(args[0]);
      }
    }
    for (const std::string& arg : args) {
      collect_namespaced_candidates(arg, out);
    }
  }
}

void scan_installed_cmake_candidates(const fs::path& abs_prefix, std::set<std::string>& out) {
  std::error_code error;
  fs::recursive_directory_iterator it(abs_prefix, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    if (ascii_lower(it->path().extension().string()) != ".cmake") {
      continue;
    }
    if (auto content = read_file(it->path())) {
      scan_cmake_for_target_candidates(*content, out);
    }
  }
}

// Whether a CMake file in `config_dir` calls find_dependency() or find_package() for `package`.
// A config file that loads a dependency only when it is not loaded yet
// (`if(NOT boost_assert_FOUND) find_dependency(boost_assert ...)`, as Boost's do) makes no
// lookup when the probe has loaded that package before, and still loads it for a consumer.
// Only a yes counts: a list of dependencies can be spelled in any way (Qt's is data for a
// macro), so a no is settled by loading the package alone (`loads_alone`).
bool names_dependency(const fs::path& config_dir, std::string_view package) {
  const std::string wanted = ascii_lower(package);
  std::error_code error;
  for (fs::directory_iterator it(config_dir, error), end; !error && it != end;
       it.increment(error)) {
    if (ascii_lower(it->path().extension().string()) != ".cmake") {
      continue;
    }
    const std::string text = read_file(it->path()).value_or("");
    CMakeReader reader(text);
    while (const auto command = reader.next()) {
      if ((command->name == "find_dependency" || command->name == "find_package") &&
          !command->args.empty() && ascii_lower(command->args.front()) == wanted) {
        return true;
      }
    }
  }
  return false;
}

std::string_view strip_cr(std::string_view line) {
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  return line;
}

struct DiscoveredConfig {
  std::string find;
  std::string config_dir_rel;
  fs::path config_dir_abs;
};

struct ProbeLookup {
  std::string find;
  bool module_mode = false;
  std::string config_dir_rel;
  fs::path config_dir_abs;
  // Set for a package that loads nothing without components: each is looked up in turn, and
  // once more alone in a directory of its own, to learn which targets it brings.
  std::vector<std::string> components = {};
};

// Returns the CMake package name before `Config.cmake`, `-config.cmake` or `.cps`, or nullopt.
// Version files (`*ConfigVersion.cmake`, `*-config-version.cmake`, `*VersionConfig.cmake`,
// `*-version-config.cmake`) are ignored.
std::optional<std::string> config_package_name(std::string_view filename) {
  std::string_view stem;
  if (filename.ends_with("Config.cmake")) {
    stem = filename.substr(0, filename.size() - std::string_view("Config.cmake").size());
  } else if (filename.ends_with("-config.cmake")) {
    stem = filename.substr(0, filename.size() - std::string_view("-config.cmake").size());
  } else if (filename.ends_with(".cps")) {
    stem = filename.substr(0, filename.size() - std::string_view(".cps").size());
    if (stem.find('@') != std::string_view::npos) {
      return std::nullopt;
    }
  } else {
    return std::nullopt;
  }
  if (stem.empty()) {
    return std::nullopt;
  }
  // Compared with case: boost_conversion-config.cmake is a package.
  if (filename.ends_with(".cmake") && (stem.ends_with("-version") || stem.ends_with("Version"))) {
    return std::nullopt;
  }
  return std::string(stem);
}

// A file name as it can be shown: control characters become '?'.
std::string printable(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    const auto c = static_cast<unsigned char>(ch);
    if (c < 0x20 || c == 0x7f) {
      ch = '?';
    }
  }
  return out;
}

// A CMake package name the hook accepts.
bool is_valid_package_name(std::string_view name) {
  return !name.empty() && std::all_of(name.begin(), name.end(), [](char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == '_' || ch == '.' || ch == '+' || ch == '-';
  });
}

// Whether CMake, searching a prefix for the package `find`, looks in its folder `dir` (`.` for the
// prefix itself): `<name>*/`, `lib*/<arch>/` or `share/`, `cmake/`, `<name>*/` and `cmake/`, each
// there or not, in that order.
bool is_searched_for(const fs::path& dir, std::string_view find) {
  std::vector<std::string> parts;
  for (const fs::path& part : dir) {
    if (part != ".") {
      parts.push_back(ascii_lower(part.string()));
    }
  }
  const std::string name = ascii_lower(find);
  std::size_t at = 0;
  const auto take = [&](const auto& matches) {
    const bool taken = at < parts.size() && matches(parts[at]);
    at += taken ? 1 : 0;
    return taken;
  };
  const auto named = [&](const std::string& part) { return part.starts_with(name); };
  const auto cmake = [](const std::string& part) { return part == "cmake"; };
  take(named);
  if (take([](const std::string& part) { return part.starts_with("lib"); })) {
    take([&](const std::string& part) { return !cmake(part) && !named(part); });
  } else {
    take([](const std::string& part) { return part == "share"; });
  }
  take(cmake);
  take(named);
  take(cmake);
  return at == parts.size();
}

// Step 1: find every *Config.cmake, *-config.cmake and .cps file under `prefix`. Those whose
// package name is not a valid one go to `skipped`.
Result<std::vector<DiscoveredConfig>> find_config_packages(const fs::path& prefix,
                                                           std::vector<SkippedFile>& skipped) {
  std::error_code error;
  if (!fs::exists(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "folder does not exist"));
  }
  if (!fs::is_directory(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "it is not a folder"));
  }

  const fs::path abs_prefix = fs::absolute(prefix, error);
  if (error) {
    return fail("cannot inspect " + prefix.string() + ": " + os_message(error));
  }
  const fs::path root = normalize_path(abs_prefix);
  std::vector<DiscoveredConfig> found;
  fs::recursive_directory_iterator it(root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    const std::string filename = it->path().filename().string();
    if (auto pkg_name = config_package_name(filename)) {
      if (!is_valid_package_name(*pkg_name)) {
        skipped.push_back(SkippedFile{printable(generic_relative(it->path(), root)),
                                      "its package name is not a valid one"});
        continue;
      }
      const fs::path dir_abs = it->path().parent_path();
      found.push_back(DiscoveredConfig{std::move(*pkg_name), generic_relative(dir_abs, root),
                                       dir_abs});
    }
  }
  if (error) {
    return fail("cannot inspect " + root.string() + ": " + os_message(error));
  }

  // Keep one config entry per case-insensitive package name: one where CMake finds it, before a
  // copy elsewhere (an example's, a template).
  std::ranges::sort(found, {}, [](const DiscoveredConfig& cfg) {
    return std::tuple(!is_searched_for(cfg.config_dir_rel, cfg.find), cfg.find,
                      cfg.config_dir_rel);
  });
  std::vector<DiscoveredConfig> unique;
  std::unordered_set<std::string> seen;
  for (DiscoveredConfig& cfg : found) {
    if (seen.insert(ascii_lower(cfg.find)).second) {
      unique.push_back(std::move(cfg));
    }
  }
  std::ranges::sort(unique, {}, &DiscoveredConfig::find);
  return unique;
}

// The components a config package's folder names: `<find><Component>Targets.cmake` and the
// `-targets`, `StaticTargets` and `SharedTargets` forms of it, the longest ending first
// (SFMLWindowStaticTargets.cmake gives Window). Sorted, each once.
std::vector<std::string> component_candidates(const fs::path& config_dir, std::string_view find) {
  static constexpr std::array<std::string_view, 6> endings = {
      "StaticTargets.cmake",    "SharedTargets.cmake",    "-static-targets.cmake",
      "-shared-targets.cmake", "Targets.cmake",          "-targets.cmake"};
  std::set<std::string> out;
  std::error_code error;
  for (fs::directory_iterator it(config_dir, error), end; !error && it != end;
       it.increment(error)) {
    const std::string filename = it->path().filename().string();
    if (!filename.starts_with(find)) {
      continue;
    }
    for (const std::string_view ending : endings) {
      if (filename.size() > find.size() + ending.size() && filename.ends_with(ending)) {
        std::string_view middle = std::string_view(filename).substr(
            find.size(), filename.size() - find.size() - ending.size());
        if (middle.starts_with('-') || middle.starts_with('_')) {
          middle.remove_prefix(1);
        }
        if (is_valid_package_name(middle)) {
          out.insert(std::string(middle));
        }
        break;
      }
    }
  }
  return std::vector<std::string>(out.begin(), out.end());
}

std::vector<std::string> build_alias_candidates(const KnownPackage& entry,
                                                const fs::path& abs_prefix,
                                                const std::vector<DiscoveredConfig>& configs) {
  std::set<std::string> candidates;
  const auto add_name = [&](std::string_view x) {
    if (x.empty()) {
      return;
    }
    const std::array<std::string, 3> variants = {std::string(x), ascii_lower(x), ascii_upper(x)};
    for (const std::string& variant : variants) {
      candidates.insert(variant + "::" + variant);
      candidates.insert(variant);
    }
  };

  add_name(entry.name);
  for (const KnownName& kn : entry.names) {
    add_name(kn.find);
  }
  for (const DiscoveredConfig& cfg : configs) {
    add_name(cfg.find);
  }
  scan_installed_cmake_candidates(abs_prefix, candidates);
  return std::vector<std::string>(candidates.begin(), candidates.end());
}

// The probe project: file name relative to its source folder -> text.
std::map<std::string, std::string>
build_probe_files(const std::vector<ProbeLookup>& lookups,
                  const std::vector<std::string>& alias_candidates,
                  const std::vector<std::string>& system_packages) {
  std::map<std::string, std::string> files;
  std::string text;
  text += "cmake_minimum_required(VERSION 3.28)\n";
  text += "project(mudprobe LANGUAGES C CXX)\n";
  // Record ALIAS targets created dynamically (e.g. inside foreach loops) as well as statically.
  // CMake keeps the command a definition replaces under its name with a `_` before it, one deep.
  // A config file that replaces add_library itself and calls _add_library, as it may, would find
  // the macro here there, and that macro itself: so CMake's own command is moved out of the way,
  // to __add_library, by replacing _add_library once.
  text += "macro(add_library)\n";
  text += "  if(\"x${ARGV1}\" STREQUAL \"xALIAS\")\n";
  text += "    set_property(GLOBAL APPEND PROPERTY _MUD_PROBE_ALIASES \"${ARGV0}\")\n";
  text += "  endif()\n";
  text += "  __add_library(${ARGN})\n";
  text += "endmacro()\n";
  text += "macro(add_executable)\n";
  text += "  if(\"x${ARGV1}\" STREQUAL \"xALIAS\")\n";
  text += "    set_property(GLOBAL APPEND PROPERTY _MUD_PROBE_ALIASES \"${ARGV0}\")\n";
  text += "  endif()\n";
  text += "  __add_executable(${ARGN})\n";
  text += "endmacro()\n";
  text += "macro(_add_library)\n  __add_library(${ARGN})\nendmacro()\n";
  text += "macro(_add_executable)\n  __add_executable(${ARGN})\nendmacro()\n";
  // Each lookup's span of the hook's request log, which holds what it loads itself, and the
  // include folders its package gives in variables.
  text += "set(_mud_spans_out \"\")\n";
  text += "set(_mud_vars_out \"\")\n";
  // Each component alone, in a directory of its own, so that what it brings is not hidden by
  // what an earlier one brought: `<component>\t<target>` lines in components.tsv.
  text += "set_property(GLOBAL PROPERTY _MUD_COMPONENT_TARGETS \"\")\n";
  std::size_t subdirs = 0;
  for (const ProbeLookup& lk : lookups) {
    for (const std::string& component : lk.components) {
      const std::string dir = "c" + std::to_string(subdirs++);
      std::string sub = "find_package(" + cmake_quoted(lk.find) + " CONFIG QUIET COMPONENTS " +
                        cmake_quoted(component) + ")\n";
      sub += "set(_mud_c " + cmake_quoted(component) + ")\n";
      sub += "get_directory_property(_mud_sub IMPORTED_TARGETS)\n";
      sub += "foreach(_mud_t IN LISTS _mud_sub)\n";
      sub += "  set_property(GLOBAL APPEND_STRING PROPERTY _MUD_COMPONENT_TARGETS "
             "\"${_mud_c}\\t${_mud_t}\\n\")\n";
      sub += "  set_property(GLOBAL APPEND PROPERTY _MUD_COMPONENT_NAMES \"${_mud_t}\")\n";
      sub += "endforeach()\n";
      files[dir + "/CMakeLists.txt"] = std::move(sub);
      text += "add_subdirectory(" + dir + ")\n";
    }
  }
  text += "get_property(_mud_component_targets GLOBAL PROPERTY _MUD_COMPONENT_TARGETS)\n";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/components.tsv\" \"${_mud_component_targets}\")\n";
  for (const ProbeLookup& lk : lookups) {
    const std::string name = cmake_quoted(lk.find);
    text += "get_property(_mud_before GLOBAL PROPERTY _MUD_REQUEST_COUNT)\n";
    if (lk.components.empty()) {
      text += "find_package(" + name + (lk.module_mode ? " MODULE QUIET)\n" : " CONFIG QUIET)\n");
    }
    for (const std::string& component : lk.components) {
      text += "find_package(" + name + " CONFIG QUIET COMPONENTS " + cmake_quoted(component) +
              ")\n";
    }
    text += "get_property(_mud_after GLOBAL PROPERTY _MUD_REQUEST_COUNT)\n";
    text += "string(APPEND _mud_spans_out " + name + " \"\\t${_mud_before}\\t${_mud_after}\\n\")\n";
    text += "foreach(_mud_v IN ITEMS";
    for (const std::string& stem : {lk.find, ascii_upper(lk.find)}) {
      text += ' ' + cmake_quoted(stem + "_INCLUDE_DIRS");
      text += ' ' + cmake_quoted(stem + "_INCLUDE_DIR");
    }
    text += ")\n";
    text += "  foreach(_mud_d IN LISTS \"${_mud_v}\")\n";
    text += "    string(APPEND _mud_vars_out " + name + " \"\\t${_mud_d}\\n\")\n";
    text += "  endforeach()\n";
    text += "endforeach()\n";
  }
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/spans.tsv\" \"${_mud_spans_out}\")\n";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/include_vars.tsv\" \"${_mud_vars_out}\")\n";
  text += "get_directory_property(_mud_imported IMPORTED_TARGETS)\n";
  // A component's lookup in its own directory may have made its targets for every directory.
  text += "get_property(_mud_component_names GLOBAL PROPERTY _MUD_COMPONENT_NAMES)\n";
  text += "foreach(_mud_t IN LISTS _mud_component_names)\n";
  text += "  if(TARGET \"${_mud_t}\")\n";
  text += "    list(APPEND _mud_imported \"${_mud_t}\")\n";
  text += "  endif()\n";
  text += "endforeach()\n";
  text += "list(REMOVE_DUPLICATES _mud_imported)\n";
  text += "set(_mud_targets_out \"\")\n";
  text += "set(_mud_paths_out \"\")\n";
  text += "foreach(_mud_t IN LISTS _mud_imported)\n";
  text += "  get_target_property(_mud_type \"${_mud_t}\" TYPE)\n";
  text += "  string(APPEND _mud_targets_out \"${_mud_t}\\t${_mud_type}\\n\")\n";
  text += "  set(_mud_loc_props IMPORTED_LOCATION IMPORTED_IMPLIB)\n";
  text += "  get_target_property(_mud_cfgs \"${_mud_t}\" IMPORTED_CONFIGURATIONS)\n";
  text += "  if(_mud_cfgs)\n";
  text += "    foreach(_mud_c IN LISTS _mud_cfgs)\n";
  text += "      string(TOUPPER \"${_mud_c}\" _mud_cu)\n";
  text += "      list(APPEND _mud_loc_props \"IMPORTED_LOCATION_${_mud_cu}\" "
          "\"IMPORTED_IMPLIB_${_mud_cu}\")\n";
  text += "    endforeach()\n";
  text += "  endif()\n";
  text += "  list(APPEND _mud_loc_props IMPORTED_LOCATION_RELEASE IMPORTED_LOCATION_DEBUG "
          "IMPORTED_LOCATION_RELWITHDEBINFO IMPORTED_LOCATION_MINSIZEREL "
          "IMPORTED_LOCATION_NOCONFIG IMPORTED_IMPLIB_RELEASE IMPORTED_IMPLIB_DEBUG "
          "IMPORTED_IMPLIB_RELWITHDEBINFO IMPORTED_IMPLIB_MINSIZEREL IMPORTED_IMPLIB_NOCONFIG)\n";
  text += "  list(REMOVE_DUPLICATES _mud_loc_props)\n";
  text += "  foreach(_mud_p IN LISTS _mud_loc_props ITEMS INTERFACE_INCLUDE_DIRECTORIES "
          "INTERFACE_SYSTEM_INCLUDE_DIRECTORIES)\n";
  text += "    get_target_property(_mud_val \"${_mud_t}\" \"${_mud_p}\")\n";
  text += "    if(_mud_val)\n";
  // Before the list is split: a generator expression may hold a list itself.
  text += "      string(REGEX REPLACE \"[$]<INSTALL_INTERFACE:([^<>]*)>\" \"\\\\1\" _mud_val "
          "\"${_mud_val}\")\n";
  text += "      string(GENEX_STRIP \"${_mud_val}\" _mud_val)\n";
  text += "      foreach(_mud_item IN LISTS _mud_val)\n";
  text += "        if(_mud_item)\n";
  text += "          string(APPEND _mud_paths_out \"${_mud_t}\\t${_mud_p}\\t${_mud_item}\\n\")\n";
  text += "        endif()\n";
  text += "      endforeach()\n";
  text += "    endif()\n";
  text += "  endforeach()\n";
  text += "endforeach()\n";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/targets.tsv\" \"${_mud_targets_out}\")\n";
  // Every `A::B` an imported target links that is not defined once the lookups are done. A
  // platform package's target is looked up first, and reported only if that fails.
  text += "set(_mud_system_packages";
  for (const std::string& name : system_packages) {
    text += ' ';
    text += cmake_quoted(ascii_lower(name));
  }
  text += ")\n";
  text += R"(set(_mud_links_out "")
set(_mud_defined_out "")
foreach(_mud_t IN LISTS _mud_imported)
  get_target_property(_mud_links "${_mud_t}" INTERFACE_LINK_LIBRARIES)
  if(NOT _mud_links)
    continue()
  endif()
  string(REGEX REPLACE "[$]<LINK_ONLY:([^<>]*)>" "\\1" _mud_links "${_mud_links}")
  string(GENEX_STRIP "${_mud_links}" _mud_links)
  foreach(_mud_l IN LISTS _mud_links)
    if(TARGET "${_mud_l}")
      string(APPEND _mud_defined_out "${_mud_t}\t${_mud_l}\n")
      continue()
    endif()
    if(NOT _mud_l MATCHES "^([A-Za-z0-9_.+-]+)::[A-Za-z0-9_.+-]+$")
      continue()
    endif()
    set(_mud_ns "${CMAKE_MATCH_1}")
    set(_mud_kind "undefined")
    string(TOLOWER "${_mud_ns}" _mud_ns_lower)
    if(_mud_ns_lower IN_LIST _mud_system_packages)
      find_package(${_mud_ns} QUIET)
      if(TARGET "${_mud_l}")
        continue()
      endif()
      set(_mud_kind "platform")
    endif()
    string(APPEND _mud_links_out "${_mud_t}\t${_mud_l}\t${_mud_kind}\n")
  endforeach()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/links.tsv" "${_mud_links_out}")
file(WRITE "${CMAKE_BINARY_DIR}/defined_links.tsv" "${_mud_defined_out}")
# What each imported target gives to what links it: the library files and the link-interface
# items of every target it reaches, `root<TAB>item` per line.
function(_mud_walk_links root target)
  get_property(seen GLOBAL PROPERTY _MUD_WALK_SEEN)
  if("${target}" IN_LIST seen)
    return()
  endif()
  set_property(GLOBAL APPEND PROPERTY _MUD_WALK_SEEN "${target}")
  get_target_property(aliased "${target}" ALIASED_TARGET)
  if(aliased)
    set(target "${aliased}")
  endif()
  set(props INTERFACE_LINK_LIBRARIES INTERFACE_LINK_OPTIONS IMPORTED_LINK_INTERFACE_LIBRARIES
    IMPORTED_LINK_DEPENDENT_LIBRARIES IMPORTED_LOCATION IMPORTED_IMPLIB)
  get_target_property(configs "${target}" IMPORTED_CONFIGURATIONS)
  if(configs)
    foreach(config IN LISTS configs)
      string(TOUPPER "${config}" config)
      list(APPEND props IMPORTED_LINK_INTERFACE_LIBRARIES_${config}
        IMPORTED_LINK_DEPENDENT_LIBRARIES_${config} IMPORTED_LOCATION_${config}
        IMPORTED_IMPLIB_${config})
    endforeach()
  endif()
  foreach(prop IN LISTS props)
    get_target_property(values "${target}" ${prop})
    if(NOT values)
      continue()
    endif()
    foreach(item IN LISTS values)
      set(bare "${item}")
      if(bare MATCHES "^[$]<LINK_ONLY:(.+)>$")
        set(bare "${CMAKE_MATCH_1}")
      endif()
      if(TARGET "${bare}")
        _mud_walk_links("${root}" "${bare}")
      elseif(NOT item STREQUAL "")
        set_property(GLOBAL APPEND_STRING PROPERTY _MUD_WALK_OUT "${root}\t${item}\n")
      endif()
    endforeach()
  endforeach()
endfunction()
set_property(GLOBAL PROPERTY _MUD_WALK_OUT "")
foreach(_mud_t IN LISTS _mud_imported)
  set_property(GLOBAL PROPERTY _MUD_WALK_SEEN "")
  _mud_walk_links("${_mud_t}" "${_mud_t}")
endforeach()
get_property(_mud_walk_out GLOBAL PROPERTY _MUD_WALK_OUT)
file(WRITE "${CMAKE_BINARY_DIR}/link_items.tsv" "${_mud_walk_out}")
# What the packages set for their users to read, as CMake has it: `variable<TAB>item` per line, by
# the endings of is_result_variable (checks.cpp). A target is judged as one. A name that starts with
# `_` is a file's own, by CMake's convention, and nobody reads it.
get_cmake_property(_mud_all VARIABLES)
list(FILTER _mud_all EXCLUDE REGEX "^_|^CMAKE_")
set(_mud_results_out "")
foreach(_mud_v IN LISTS _mud_all)
  string(TOLOWER "${_mud_v}" _mud_lower)
  if(_mud_lower MATCHES "_(library|libraries|libs|library_dirs?|include_dirs?|includes)$")
    foreach(_mud_item IN LISTS "${_mud_v}")
      if(NOT _mud_item STREQUAL "" AND NOT TARGET "${_mud_item}" AND NOT _mud_item MATCHES "[\t\n]")
        string(APPEND _mud_results_out "${_mud_v}\t${_mud_item}\n")
      endif()
    endforeach()
  endif()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/results.tsv" "${_mud_results_out}")
)";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/target_paths.tsv\" \"${_mud_paths_out}\")\n";
  text += "set(_mud_alias_candidates";
  for (const std::string& candidate : alias_candidates) {
    text += ' ';
    text += cmake_quoted(candidate);
  }
  text += ")\n";
  text += "get_property(_mud_captured_aliases GLOBAL PROPERTY _MUD_PROBE_ALIASES)\n";
  text += "if(_mud_captured_aliases)\n";
  text += "  list(APPEND _mud_alias_candidates ${_mud_captured_aliases})\n";
  text += "endif()\n";
  text += "set(_mud_aliases_out \"\")\n";
  text += "if(_mud_alias_candidates)\n";
  text += "  list(REMOVE_DUPLICATES _mud_alias_candidates)\n";
  text += "  foreach(_mud_t IN LISTS _mud_alias_candidates)\n";
  text += "    if(TARGET \"${_mud_t}\")\n";
  text += "      get_target_property(_mud_aliased \"${_mud_t}\" ALIASED_TARGET)\n";
  text += "      if(NOT \"${_mud_aliased}\" STREQUAL \"_mud_aliased-NOTFOUND\" AND NOT "
          "\"${_mud_aliased}\" STREQUAL \"\")\n";
  text += "        get_target_property(_mud_type \"${_mud_t}\" TYPE)\n";
  text += "        string(APPEND _mud_aliases_out \"${_mud_t}\\t${_mud_aliased}\\t${_mud_type}\\n\")\n";
  text += "      endif()\n";
  text += "    endif()\n";
  text += "  endforeach()\n";
  text += "endif()\n";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/aliases.tsv\" \"${_mud_aliases_out}\")\n";
  files["CMakeLists.txt"] = std::move(text);
  return files;
}

struct AliasInfo {
  std::string aliased_target;
  std::string type;
};

struct TargetPathProp {
  std::string property;
  std::string value;
};

std::map<std::string, std::vector<TargetPathProp>> parse_target_paths_tsv(std::string_view text) {
  std::map<std::string, std::vector<TargetPathProp>> out;
  while (!text.empty()) {
    const std::size_t nl = text.find('\n');
    const std::string_view line = strip_cr(nl == std::string_view::npos ? text : text.substr(0, nl));
    text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
    const std::size_t tab1 = line.find('\t');
    if (tab1 == std::string_view::npos || tab1 == 0) {
      continue;
    }
    const std::size_t tab2 = line.find('\t', tab1 + 1);
    if (tab2 == std::string_view::npos) {
      continue;
    }
    out[std::string(line.substr(0, tab1))].push_back(
        TargetPathProp{std::string(line.substr(tab1 + 1, tab2 - tab1 - 1)),
                       std::string(line.substr(tab2 + 1))});
  }
  return out;
}

std::optional<fs::path> extract_target_path(std::string_view raw) {
  while (raw.starts_with("$<") && raw.ends_with('>')) {
    if (raw.starts_with("$<BUILD_INTERFACE:")) {
      return std::nullopt;
    }
    if (raw.starts_with("$<INSTALL_INTERFACE:")) {
      raw.remove_prefix(std::string_view("$<INSTALL_INTERFACE:").size());
      raw.remove_suffix(1);
      continue;
    }
    break;
  }
  if (raw.empty() || raw.find("$<") != std::string_view::npos) {
    return std::nullopt;
  }
  const fs::path path(raw);
  if (!path.is_absolute()) {
    return std::nullopt;
  }
  return path;
}

bool is_within_any(const fs::path& path, const std::vector<fs::path>& prefixes) {
  for (const fs::path& prefix : prefixes) {
    if (is_within(path, prefix)) {
      return true;
    }
  }
  return false;
}

std::map<std::string, std::string> parse_targets_tsv(std::string_view text) {
  std::map<std::string, std::string> types;
  while (!text.empty()) {
    const std::size_t nl = text.find('\n');
    const std::string_view line = strip_cr(nl == std::string_view::npos ? text : text.substr(0, nl));
    text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos || tab == 0) {
      continue;
    }
    types[std::string(line.substr(0, tab))] = std::string(line.substr(tab + 1));
  }
  return types;
}

std::map<std::string, AliasInfo> parse_aliases_tsv(std::string_view text) {
  std::map<std::string, AliasInfo> aliases;
  while (!text.empty()) {
    const std::size_t nl = text.find('\n');
    const std::string_view line = strip_cr(nl == std::string_view::npos ? text : text.substr(0, nl));
    text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
    const std::size_t tab1 = line.find('\t');
    if (tab1 == std::string_view::npos || tab1 == 0) {
      continue;
    }
    const std::size_t tab2 = line.find('\t', tab1 + 1);
    if (tab2 == std::string_view::npos) {
      continue;
    }
    aliases[std::string(line.substr(0, tab1))] =
        AliasInfo{std::string(line.substr(tab1 + 1, tab2 - tab1 - 1)),
                  std::string(line.substr(tab2 + 1))};
  }
  return aliases;
}

std::string extract_cmake_error(std::string_view stderr_text, std::string_view stdout_text,
                                int exit_code) {
  const auto take_excerpt = [](std::string_view text) -> std::string {
    const std::size_t marker = text.find("CMake Error");
    if (marker != std::string_view::npos) {
      text.remove_prefix(marker);
    }
    std::string out;
    int lines = 0;
    constexpr int kMaxLines = 8;
    constexpr std::size_t kMaxChars = 400;
    while (!text.empty() && lines < kMaxLines && out.size() < kMaxChars) {
      const std::size_t nl = text.find('\n');
      const std::string_view line =
          strip_cr(nl == std::string_view::npos ? text : text.substr(0, nl));
      text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
      if (line.empty() && out.empty()) {
        continue;
      }
      if (!out.empty()) {
        out.push_back('\n');
      }
      out.append(line);
      ++lines;
    }
    if (out.size() > kMaxChars) {
      out.resize(kMaxChars);
    }
    while (!out.empty() && (out.back() == '\n' || out.back() == ' ' || out.back() == '\t')) {
      out.pop_back();
    }
    return out;
  };

  if (stderr_text.find("CMake Error") != std::string_view::npos) {
    return take_excerpt(stderr_text);
  }
  if (stdout_text.find("CMake Error") != std::string_view::npos) {
    return take_excerpt(stdout_text);
  }
  if (std::string err = take_excerpt(stderr_text); !err.empty()) {
    return err;
  }
  if (std::string out = take_excerpt(stdout_text); !out.empty()) {
    return out;
  }
  return "cmake exited with code " + std::to_string(exit_code);
}

// Why one of `targets` cannot be used, or empty: an absolute include folder or a library file
// that does not exist, or a linked `A::B` that is not defined once the package and what it was
// built against are loaded (`links`, from links.tsv).
std::string unusable_target(const std::set<std::string>& targets,
                            const std::map<std::string, std::vector<TargetPathProp>>& paths,
                            const std::map<std::string, std::vector<TargetPathProp>>& links) {
  for (const std::string& target : targets) {
    if (const auto it = paths.find(target); it != paths.end()) {
      for (const TargetPathProp& prop : it->second) {
        const auto path = extract_target_path(prop.value);
        if (!path) {
          continue;
        }
        std::error_code error;
        const bool include = prop.property.starts_with("INTERFACE_");
        if (include && !fs::is_directory(*path, error)) {
          return "target " + target + " has the include folder " + path->generic_string() +
                 ", which does not exist";
        }
        if (!include && !fs::exists(*path, error)) {
          return "target " + target + " has the library file " + path->generic_string() +
                 ", which does not exist";
        }
      }
    }
    if (const auto it = links.find(target); it != links.end() && !it->second.empty()) {
      const TargetPathProp& link = it->second.front();
      if (link.value == "platform") {
        return "target " + target + " links " + link.property +
               ", a platform package that cannot be found on this machine";
      }
      return "target " + target + " links " + link.property +
             ", which neither it nor what it was built against defines";
    }
  }
  return {};
}

// A lookup for Python's development files: a FindPython `Development` component, or PythonLibs.
bool python_development(const Request& req) {
  if (req.kind != Request::Kind::find_package) {
    return false;
  }
  if (req.name == "PythonLibs") {
    return true;
  }
  return (req.name == "Python" || req.name == "Python3") &&
         std::ranges::any_of(req.components, [](const std::string& component) {
           return component.starts_with("Development");
         });
}

struct PassResult {
  int exit_code = 0;
  bool python_development = false;
  std::string error_excerpt;
  std::vector<ExportedPackage> packages;
  std::vector<BrokenConfig> broken;
  std::vector<BrokenConfig> not_found;
  std::vector<LinkItem> links; // of the targets of `packages` and `broken`
  std::vector<LinkItem> variables;
  std::vector<TargetIncludes> target_includes;
};

// link_items.tsv: `root<TAB>item` per line.
std::map<std::string, std::vector<std::string>> parse_link_items_tsv(std::string_view text) {
  std::map<std::string, std::vector<std::string>> out;
  while (!text.empty()) {
    const std::size_t nl = text.find('\n');
    const std::string_view line = strip_cr(nl == std::string_view::npos ? text : text.substr(0, nl));
    text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos || tab == 0) {
      continue;
    }
    out[std::string(line.substr(0, tab))].emplace_back(line.substr(tab + 1));
  }
  return out;
}

// Deduplicates `names` case-insensitively, preferring explicit `find` casings over `pkg_name`
// and module-only spellings on ties so Find<Name>.cmake matches on case-sensitive filesystems.
std::vector<KnownName> preferred_entry_names(std::string_view pkg_name,
                                             const std::vector<KnownName>& names,
                                             const std::unordered_set<std::string>& module_only) {
  struct Choice {
    std::string find;
    bool marked_module_only = false;
    bool differs = false;
  };
  std::vector<Choice> chosen;
  std::map<std::string, std::size_t> by_lower;
  for (const KnownName& kn : names) {
    if (kn.find.empty()) {
      continue;
    }
    const std::string lower = ascii_lower(kn.find);
    const bool differs = kn.find != pkg_name;
    const auto it = by_lower.find(lower);
    if (it == by_lower.end()) {
      by_lower.emplace(lower, chosen.size());
      chosen.push_back(Choice{kn.find, kn.module_only, differs});
    } else {
      Choice& existing = chosen[it->second];
      if ((differs && !existing.differs) ||
          (differs == existing.differs && kn.module_only && !existing.marked_module_only)) {
        existing = Choice{kn.find, kn.module_only, differs};
      }
    }
  }
  std::vector<KnownName> out;
  out.reserve(chosen.size());
  for (const Choice& choice : chosen) {
    out.push_back(KnownName{choice.find, {}, module_only.contains(ascii_lower(choice.find))});
  }
  return out;
}

// The component of each of `targets`, a package found with components: of the components whose
// lookup alone brought the target, the one that brought the fewest of the package's targets
// (`owned`), so that SFML::System belongs to System and not to Window, which loads it too. An
// alias belongs to the component of the target it names.
void assign_components(std::vector<ExportedTarget>& targets, const std::set<std::string>& owned,
                       const std::vector<std::string>& components,
                       const std::map<std::string, std::vector<std::string>>& brought) {
  std::map<std::string, std::set<std::string>> sets;
  for (const std::string& component : components) {
    std::set<std::string>& set = sets[component];
    if (const auto it = brought.find(component); it != brought.end()) {
      for (const std::string& target : it->second) {
        if (owned.contains(target)) {
          set.insert(target);
        }
      }
    }
  }
  for (ExportedTarget& target : targets) {
    const std::string& name = target.alias_of.empty() ? target.name : target.alias_of;
    const std::set<std::string>* best = nullptr;
    for (const std::string& component : components) {
      const std::set<std::string>& set = sets.at(component);
      if (set.contains(name) && (best == nullptr || set.size() < best->size())) {
        best = &set;
        target.component = component;
      }
    }
  }
}

// The configure of the probe project in `pass_dir` (its `src`, `build` and `hook` folders), told
// of `state`.
Command probe_command(const ProbeRequest& request, const fs::path& pass_dir,
                      const HookState& state) {
  std::vector<fs::path> prefixes;
  prefixes.reserve(state.known.size());
  for (const KnownPackage& known : state.known) {
    prefixes.push_back(known.prefix);
  }

  Command cmd;
  cmd.program = request.tools.cmake;
  cmd.args = {
      "-S",
      (pass_dir / "src").generic_string(),
      "-B",
      (pass_dir / "build").generic_string(),
      "-G",
      "Ninja",
      "-DCMAKE_MAKE_PROGRAM=" + request.tools.ninja.generic_string(),
  };
  if (!request.toolchain_file.empty()) {
    cmd.args.push_back("-DCMAKE_TOOLCHAIN_FILE=" + request.toolchain_file.generic_string());
  }
  if (!request.build_type.empty()) {
    cmd.args.push_back("-DCMAKE_BUILD_TYPE=" + request.build_type);
  }
  const std::vector<std::string> hargs = hook_arguments(request.hook_file, pass_dir / "hook", prefixes);
  cmd.args.insert(cmd.args.end(), hargs.begin(), hargs.end());
  if (!request.tools.python.empty()) {
    const std::string py = request.tools.python.generic_string();
    cmd.args.push_back("-DPython3_EXECUTABLE=" + py);
    cmd.args.push_back("-DPython_EXECUTABLE=" + py);
    cmd.args.push_back("-DPYTHON_EXECUTABLE=" + py);
  }
  if (!request.checked_build.empty()) {
    // CMake reads these instead of trying the compilers, when the cache says that it has. An error
    // here only leaves it to try them.
    const fs::path checks = fs::path("CMakeFiles") / request.tools.cmake_version;
    std::error_code error;
    fs::create_directories(pass_dir / "build" / checks, error);
    bool copied = false;
    for (const char* file : {"CMakeSystem.cmake", "CMakeCCompiler.cmake", "CMakeCXXCompiler.cmake"}) {
      copied = fs::copy_file(request.checked_build / checks / file,
                             pass_dir / "build" / checks / file,
                             fs::copy_options::overwrite_existing, error) ||
               copied;
    }
    if (copied) {
      cmd.args.push_back("-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1");
    }
  }
  cmd.args.push_back("--no-warn-unused-cli");
  if (!request.environment.empty()) {
    cmd.base_env = request.environment;
  }
  return cmd;
}

// ` COMPONENTS a b`, quoted, or nothing.
std::string components_text(const std::vector<std::string>& components) {
  std::string text;
  for (const std::string& component : components) {
    text += (text.empty() ? " COMPONENTS " : " ") + cmake_quoted(component);
  }
  return text;
}

// What each lookup's package looks up itself, of the packages of `lookups`: names in lower case.
// A package loaded before is often not asked for again (`if(NOT Qt6Core_FOUND)`), so once all
// are loaded each config file is read again with every `<Name>_FOUND` unset, and the hook only
// notes what it asks for. A file that does not stand a second reading ends the list early: only
// what is in it counts.
std::map<std::string, std::set<std::string>>
looks_up_itself(const ProbeRequest& request, const fs::path& pass_dir, const HookState& state,
                const std::vector<ProbeLookup>& lookups) {
  std::string text = "cmake_minimum_required(VERSION 3.28)\nproject(mudprobe LANGUAGES C CXX)\n";
  std::string names;
  std::string noted;
  std::string again;
  for (const ProbeLookup& lookup : lookups) {
    const std::string name = cmake_quoted(lookup.find);
    const std::string components = components_text(lookup.components);
    text += "find_package(" + name + (lookup.module_mode ? " MODULE" : " CONFIG") + " QUIET" +
            components + ")\n";
    names += " " + name;
    noted += " " + cmake_quoted(ascii_lower(lookup.find));
    if (!lookup.module_mode) {
      again += "_mud_read_again(" + name + " " +
               cmake_quoted(lookup.config_dir_abs.generic_string()) + components + ")\n";
    }
  }
  text += "set(_mud_file \"${CMAKE_BINARY_DIR}/noted.tsv\")\n"
          "file(WRITE \"${_mud_file}\" \"\")\n"
          "set_property(GLOBAL PROPERTY _MUD_NOTED_FILE \"${_mud_file}\")\n"
          "set_property(GLOBAL PROPERTY _MUD_NOTED_NAMES" +
          noted +
          ")\n"
          "function(_mud_read_again _mud_find _mud_dir)\n"
          "  foreach(_mud_name IN ITEMS" +
          names +
          ")\n"
          "    unset(\"${_mud_name}_FOUND\")\n"
          "  endforeach()\n"
          "  set(\"${_mud_find}_DIR\" \"${_mud_dir}\")\n"
          "  file(APPEND \"${_mud_file}\" \"${_mud_find}\\n\")\n"
          "  find_package(\"${_mud_find}\" CONFIG QUIET ${ARGN} BYPASS_PROVIDER)\n"
          "endfunction()\n" +
          again;
  std::map<std::string, std::set<std::string>> found;
  if (!write_file(pass_dir / "src" / "CMakeLists.txt", text) ||
      !write_hook_state(pass_dir / "hook", state) ||
      !capture(probe_command(request, pass_dir, state))) {
    return found;
  }
  std::istringstream lines(read_file(pass_dir / "build" / "noted.tsv").value_or(""));
  std::set<std::string>* current = nullptr;
  for (std::string line; std::getline(lines, line);) {
    line = std::string(strip_cr(line));
    if (line.starts_with('\t')) {
      if (current != nullptr) {
        current->insert(line.substr(1));
      }
    } else {
      current = &found[ascii_lower(line)];
    }
  }
  return found;
}

// Of `wanted` (lookup -> targets), what each lookup defines when it is made in a directory of
// its own, where nothing an earlier lookup loaded is visible. Nullopt when that configure fails.
// What the entry was built against is loaded once, for every directory: the hook loads it before
// it answers for the entry, and for each of Qt's eighty packages in doubt that is all of Qt.
std::optional<std::set<std::pair<std::string, std::string>>>
loads_alone(const ProbeRequest& request, const fs::path& pass_dir, const HookState& state,
            const std::vector<std::pair<const ProbeLookup*, std::set<std::string>>>& wanted) {
  std::string text = "cmake_minimum_required(VERSION 3.28)\nproject(mudprobe LANGUAGES C CXX)\n"
                     "file(WRITE \"${CMAKE_BINARY_DIR}/alone.tsv\" \"\")\n";
  std::map<std::string, const KnownName*> dependencies;
  for (const KnownPackage& known : state.known) {
    for (const KnownName& name : known.names) {
      dependencies.emplace(ascii_lower(name.find), &name);
    }
  }
  text += "find_package(Threads QUIET GLOBAL)\n";
  std::string loaded = "set_property(DIRECTORY PROPERTY _MUD_LOADED_THREADS TRUE)\n";
  for (const std::string& find : request.entry.built_against) {
    const std::string lower = ascii_lower(find);
    const auto known = dependencies.find(lower);
    text += "find_package(" + cmake_quoted(find) + " QUIET" +
            (known == dependencies.end() ? "" : components_text(known->second->components)) +
            " GLOBAL)\n";
    // What the hook marks a directory with once it has loaded a dependency there.
    loaded += "set_property(DIRECTORY PROPERTY " + cmake_quoted("_MUD_LOADED_" + lower) +
              " TRUE)\n";
  }
  for (std::size_t i = 0; i < wanted.size(); ++i) {
    const auto& [lookup, targets] = wanted[i];
    const std::string dir = "p" + std::to_string(i);
    std::string sub = loaded + "find_package(" + cmake_quoted(lookup->find) +
                      (lookup->module_mode ? " MODULE QUIET" : " CONFIG QUIET") +
                      components_text(lookup->components) + ")\n";
    for (const std::string& target : targets) {
      sub += "if(TARGET " + cmake_quoted(target) + ")\n" +
             "  file(APPEND \"${CMAKE_BINARY_DIR}/alone.tsv\" " +
             cmake_quoted(lookup->find + "\t" + target + "\n") + ")\nendif()\n";
    }
    if (!write_file(pass_dir / "src" / dir / "CMakeLists.txt", sub)) {
      return std::nullopt;
    }
    text += "add_subdirectory(" + dir + ")\n";
  }
  if (!write_file(pass_dir / "src" / "CMakeLists.txt", text) ||
      !write_hook_state(pass_dir / "hook", state)) {
    return std::nullopt;
  }
  const auto ran = capture(probe_command(request, pass_dir, state));
  const auto found = read_file(pass_dir / "build" / "alone.tsv");
  if (!ran || ran->exit_code != 0 || !found) {
    return std::nullopt;
  }
  std::set<std::pair<std::string, std::string>> out;
  for (const auto& [find, targets] : parse_link_items_tsv(*found)) {
    for (const std::string& target : targets) {
      out.emplace(find, target);
    }
  }
  return out;
}

// Runs one probe configure for `lookups` under `pass_dir`.
Result<PassResult> run_probe_pass(const ProbeRequest& request, const fs::path& abs_prefix,
                                  const fs::path& pass_dir,
                                  const std::vector<ProbeLookup>& lookups,
                                  const std::vector<DiscoveredConfig>& all_config_packages,
                                  const std::unordered_set<std::string>& module_only_lower,
                                  const std::vector<KnownName>& entry_names,
                                  const std::vector<std::string>& alias_candidates,
                                  bool module_pass) {
  const fs::path src_dir = pass_dir / "src";
  const fs::path build_dir = pass_dir / "build";
  const fs::path hook_dir = pass_dir / "hook";

  for (const auto& [file, text] :
       build_probe_files(lookups, alias_candidates, request.visible.system_allowlist)) {
    if (auto written = write_file(src_dir / file, text); !written) {
      return std::unexpected(written.error());
    }
  }

  // Build HookState: what the entry was built against, plus the entry itself.
  // Skip any CMake package name already owned by a dependency so shadowed configs cannot abort
  // the probe or override the dependency.
  HookState state = request.visible;
  KnownPackage self_pkg = request.entry;
  self_pkg.prefix = abs_prefix;
  self_pkg.names.clear();
  // The probe learns what the package's own files define: not the aliases mud adds to them.
  self_pkg.aliases.clear();
  std::unordered_set<std::string> added_names;
  for (const KnownPackage& dep : state.known) {
    for (const KnownName& kn : dep.names) {
      if (!kn.find.empty()) {
        added_names.insert(ascii_lower(kn.find));
      }
    }
  }

  if (!module_pass) {
    // Include every non-module-only discovered config so intra-prefix find_dependency calls resolve.
    for (const DiscoveredConfig& cfg : all_config_packages) {
      const std::string lower = ascii_lower(cfg.find);
      if (module_only_lower.contains(lower)) {
        continue;
      }
      if (added_names.insert(lower).second) {
        self_pkg.names.push_back(KnownName{cfg.find, cfg.config_dir_abs, false});
      }
    }
    for (const KnownName& kn : entry_names) {
      const std::string lower = ascii_lower(kn.find);
      if (added_names.insert(lower).second) {
        self_pkg.names.push_back(kn);
      }
    }
  } else {
    // Module-mode lookups: leave config_dir empty and mark module_only so Find modules answer them.
    for (const ProbeLookup& lk : lookups) {
      const std::string lower = ascii_lower(lk.find);
      if (added_names.insert(lower).second) {
        self_pkg.names.push_back(KnownName{lk.find, {}, true});
      }
    }
    for (const DiscoveredConfig& cfg : all_config_packages) {
      const std::string lower = ascii_lower(cfg.find);
      if (!module_only_lower.contains(lower) && added_names.insert(lower).second) {
        self_pkg.names.push_back(KnownName{cfg.find, cfg.config_dir_abs, false});
      }
    }
    for (const KnownName& kn : entry_names) {
      const std::string lower = ascii_lower(kn.find);
      if (added_names.insert(lower).second) {
        self_pkg.names.push_back(kn);
      }
    }
  }

  state.known.push_back(std::move(self_pkg));

  if (auto wrote_state = write_hook_state(hook_dir, state); !wrote_state) {
    return std::unexpected(wrote_state.error());
  }

  const Command cmd = probe_command(request, pass_dir, state);
  auto ran = capture(cmd);
  if (!ran) {
    return std::unexpected(ran.error());
  }

  PassResult result;
  result.exit_code = ran->exit_code;
  if (ran->exit_code != 0) {
    const std::string excerpt = extract_cmake_error(ran->err, ran->out, ran->exit_code);
    auto requests = read_requests(hook_dir);
    if (!requests) {
      return std::unexpected(requests.error());
    }
    result.python_development = std::ranges::any_of(*requests, python_development);
    // One that ends with no error of CMake's (it was killed, or the machine had no memory left)
    // says nothing of the package, and what is said of it here is kept with the entry.
    if (requests->empty() || (ran->err + ran->out).find("CMake Error") == std::string::npos) {
      return fail("probe configure failed: " + excerpt);
    }
    result.error_excerpt = excerpt;
    return result;
  }

  std::map<std::string, std::string> target_types;
  if (auto tsv = read_file(build_dir / "targets.tsv")) {
    target_types = parse_targets_tsv(*tsv);
  }
  std::map<std::string, std::vector<TargetPathProp>> target_paths;
  if (auto ptsv = read_file(build_dir / "target_paths.tsv")) {
    target_paths = parse_target_paths_tsv(*ptsv);
  }
  std::map<std::string, AliasInfo> aliases;
  if (auto atsv = read_file(build_dir / "aliases.tsv")) {
    aliases = parse_aliases_tsv(*atsv);
  }
  std::map<std::string, std::vector<TargetPathProp>> undefined_links;
  if (auto ltsv = read_file(build_dir / "links.tsv")) {
    undefined_links = parse_target_paths_tsv(*ltsv);
  }
  std::map<std::string, std::vector<std::string>> link_items;
  if (auto itsv = read_file(build_dir / "link_items.tsv")) {
    link_items = parse_link_items_tsv(*itsv);
  }
  std::map<std::string, std::vector<std::string>> defined_links;
  if (auto dtsv = read_file(build_dir / "defined_links.tsv")) {
    defined_links = parse_link_items_tsv(*dtsv);
  }
  // Per lookup (lower case): the indices of the hook's requests it made, itself first.
  std::map<std::string, std::pair<std::size_t, std::size_t>> spans;
  if (auto stsv = read_file(build_dir / "spans.tsv")) {
    for (const auto& [find, props] : parse_target_paths_tsv(*stsv)) {
      for (const TargetPathProp& prop : props) {
        char* end = nullptr;
        const unsigned long before = std::strtoul(prop.property.c_str(), &end, 10);
        const unsigned long after = std::strtoul(prop.value.c_str(), &end, 10);
        spans[ascii_lower(find)] = {before, after};
      }
    }
  }
  std::map<std::string, std::vector<std::string>> include_vars;
  if (auto vtsv = read_file(build_dir / "include_vars.tsv")) {
    include_vars = parse_link_items_tsv(*vtsv);
  }
  std::map<std::string, std::vector<std::string>> component_targets;
  if (auto ctsv = read_file(build_dir / "components.tsv")) {
    component_targets = parse_link_items_tsv(*ctsv);
  }
  const auto add_links = [&](const std::set<std::string>& targets) {
    for (const std::string& target : targets) {
      if (const auto it = link_items.find(target); it != link_items.end()) {
        for (const std::string& item : it->second) {
          result.links.push_back(LinkItem{target, item});
        }
      }
    }
  };

  // Prefixes an imported target's library and include paths may point into: the entry itself,
  // its dependencies and the machine's SDK that they were let use.
  std::vector<fs::path> allowed_prefixes;
  allowed_prefixes.push_back(resolve_path(abs_prefix));
  for (const KnownPackage& dep : request.visible.known) {
    if (!dep.prefix.empty()) {
      const fs::path resolved = resolve_path(dep.prefix);
      if (!resolved.empty() &&
          std::find(allowed_prefixes.begin(), allowed_prefixes.end(), resolved) ==
              allowed_prefixes.end()) {
        allowed_prefixes.push_back(resolved);
      }
    }
  }
  for (const fs::path& sdk : request.visible.sdks) {
    allowed_prefixes.push_back(resolve_path(sdk));
  }

  auto requests = read_requests(hook_dir);
  if (!requests) {
    return std::unexpected(requests.error());
  }
  result.python_development = std::ranges::any_of(*requests, python_development);

  if (auto rtsv = read_file(build_dir / "results.tsv")) {
    for (const auto& [variable, items] : parse_link_items_tsv(*rtsv)) {
      // What a lookup of a tool sets says where the machine has it (Python3_INCLUDE_DIRS): the
      // package gives none of that to its users.
      if (std::ranges::any_of(*requests, [&](const Request& req) {
            return req.answer == Request::Answer::tool &&
                   ascii_lower(variable).starts_with(ascii_lower(req.name) + "_");
          })) {
        continue;
      }
      for (const std::string& item : items) {
        result.variables.push_back(LinkItem{variable, item});
      }
    }
  }

  std::vector<const Request*> log;
  for (const Request& req : *requests) {
    log.push_back(&req);
  }

  // Which lookup of this pass owns each target, aliases included.
  std::map<std::string, std::string> owner;
  for (const ProbeLookup& lk : lookups) {
    for (const Request& req : *requests) {
      if (req.kind == Request::Kind::find_package && req.answer == Request::Answer::store &&
          ascii_lower(req.name) == ascii_lower(lk.find)) {
        for (const std::string& target : req.targets) {
          owner.emplace(target, lk.find);
        }
      }
    }
  }
  for (const auto& [alias_name, info] : aliases) {
    if (const auto it = owner.find(info.aliased_target); it != owner.end()) {
      owner.emplace(alias_name, it->second);
    }
  }

  // A target of one lookup's package that links one another package of this prefix defines
  // must have it from a package its own lookup loads, or a consumer that loads only that
  // package goes without it: {lookup in lower case, target} -> the target it goes without.
  std::map<std::pair<std::string, std::string>, std::string> not_loaded;
  std::vector<std::pair<const ProbeLookup*, std::set<std::string>>> doubted;
  for (const ProbeLookup& lk : lookups) {
    const std::string wanted_lower = ascii_lower(lk.find);
    const auto span = spans.find(wanted_lower);
    if (span == spans.end()) {
      continue;
    }
    std::set<std::string> loaded;
    for (std::size_t i = span->second.first; i < span->second.second && i < requests->size(); ++i) {
      if ((*requests)[i].kind == Request::Kind::find_package) {
        loaded.insert(ascii_lower((*requests)[i].name));
      }
    }
    // A package loaded by an earlier lookup is not asked for again (Qt's config files skip a
    // package already found), so what a file of this package's config folder asked for in any
    // lookup is loaded by it too. Not of a folder that several packages share: there the file may
    // be another's, and CMake is asked below.
    const bool own_folder =
        !lk.config_dir_abs.empty() &&
        std::ranges::count(all_config_packages, lk.config_dir_abs,
                           &DiscoveredConfig::config_dir_abs) == 1;
    if (own_folder) {
      const fs::path own_dir = resolve_path(lk.config_dir_abs);
      for (const Request& req : *requests) {
        if (req.kind == Request::Kind::find_package && !req.from.empty() &&
            is_within(resolve_path(fs::path(req.from).parent_path()), own_dir)) {
          loaded.insert(ascii_lower(req.name));
        }
      }
    }
    std::set<std::string> doubts;
    for (const Request& req : *requests) {
      if (req.kind != Request::Kind::find_package || req.answer != Request::Answer::store ||
          ascii_lower(req.name) != wanted_lower) {
        continue;
      }
      for (const std::string& target : req.targets) {
        const auto links = defined_links.find(target);
        if (links == defined_links.end()) {
          continue;
        }
        for (const std::string& link : links->second) {
          const auto own = owner.find(link);
          if (own != owner.end() && ascii_lower(own->second) != wanted_lower &&
              !loaded.contains(ascii_lower(own->second)) &&
              !(own_folder && names_dependency(lk.config_dir_abs, own->second))) {
            not_loaded.emplace(std::pair{wanted_lower, target}, link);
            doubts.insert(link);
          }
        }
      }
    }
    if (!doubts.empty()) {
      doubted.emplace_back(&lk, std::move(doubts));
    }
  }
  const auto settle = [&](const ProbeLookup& lookup, const std::string& link) {
    std::erase_if(not_loaded, [&](const auto& item) {
      return item.first.first == ascii_lower(lookup.find) && item.second == link;
    });
  };
  if (!doubted.empty()) {
    // Asked of CMake: first of all of them at once, by following what each looks up itself.
    const auto direct = looks_up_itself(request, pass_dir / "direct", state, lookups);
    for (auto& [lookup, links] : doubted) {
      std::set<std::string> reached = {ascii_lower(lookup->find)};
      std::vector<std::string> next(reached.begin(), reached.end());
      while (!next.empty()) {
        const auto it = direct.find(next.back());
        next.pop_back();
        for (const std::string& name :
             it == direct.end() ? std::set<std::string>{} : it->second) {
          if (reached.insert(name).second) {
            next.push_back(name);
          }
        }
      }
      std::erase_if(links, [&](const std::string& link) {
        const bool loads = reached.contains(ascii_lower(owner[link]));
        if (loads) {
          settle(*lookup, link);
        }
        return loads;
      });
    }
    std::erase_if(doubted, [](const auto& item) { return item.second.empty(); });
  }
  if (!doubted.empty()) {
    // Then of those left, each on its own, which takes a directory for each and loads all it
    // needs there. When even that fails, nothing shows the package to be broken.
    const auto alone = loads_alone(request, pass_dir / "alone", state, doubted);
    for (const auto& [lookup, links] : doubted) {
      for (const std::string& link : links) {
        if (!alone || alone->contains({lookup->find, link})) {
          settle(*lookup, link);
        }
      }
    }
  }

  for (const ProbeLookup& lk : lookups) {
    const std::string wanted_lower = ascii_lower(lk.find);
    bool found = false;
    std::string rejected_reason;
    std::optional<std::size_t> refused_at;
    std::set<std::string> owned_targets;

    for (std::size_t at = 0; at < requests->size(); ++at) {
      const Request& req = (*requests)[at];
      if (req.kind != Request::Kind::find_package) {
        continue;
      }
      if (ascii_lower(req.name) != wanted_lower) {
        continue;
      }
      if (req.answer == Request::Answer::store_rejected &&
          req.reason.find("outside the store") != std::string::npos) {
        // The hook refused the store's copy, for example because its target points outside
        // the store. That is a broken package, not a missing one.
        rejected_reason = req.reason;
        continue;
      }
      if (req.answer == Request::Answer::store_rejected && !refused_at) {
        refused_at = at;
      }
      if (req.answer != Request::Answer::store) {
        continue;
      }
      if (req.found) {
        found = true;
      }
      for (const std::string& target : req.targets) {
        owned_targets.insert(target);
      }
    }

    add_links(owned_targets);
    if (!found) {
      if (!rejected_reason.empty()) {
        result.broken.push_back(BrokenConfig{lk.find, std::move(rejected_reason), {}});
      } else if (!lk.module_mode && refused_at) {
        std::string why = not_found_chain(log, *refused_at);
        if (why.empty()) {
          why = "find_package does not find it, and its config file does not say why";
        }
        result.not_found.push_back(BrokenConfig{lk.find, std::move(why), {}});
      }
      continue;
    }

    std::string bad_location;
    for (const std::string& target : owned_targets) {
      const auto it = target_paths.find(target);
      if (it == target_paths.end()) {
        continue;
      }
      for (const TargetPathProp& prop : it->second) {
        const auto extracted = extract_target_path(prop.value);
        std::error_code missing;
        if (!extracted || !fs::exists(*extracted, missing)) {
          continue; // a path that does not exist is reported as such below
        }
        if (!is_within_any(resolve_path(*extracted), allowed_prefixes)) {
          bad_location = "target " + target + " has " + prop.property +
                         " outside the store prefix: " + prop.value;
          break;
        }
      }
      if (!bad_location.empty()) {
        break;
      }
    }
    if (!bad_location.empty()) {
      result.broken.push_back(BrokenConfig{lk.find, std::move(bad_location), {}});
      continue;
    }

    ExportedPackage pkg;
    pkg.find = lk.find;
    pkg.module_mode = lk.module_mode;
    pkg.config_dir = lk.module_mode ? std::string{} : lk.config_dir_rel;

    for (const std::string& target : owned_targets) {
      const auto type_it = target_types.find(target);
      pkg.targets.push_back(
          ExportedTarget{target, type_it == target_types.end() ? std::string{} : type_it->second,
                         std::string{}});
    }
    for (const auto& [alias_name, info] : aliases) {
      if (owned_targets.contains(info.aliased_target) && !owned_targets.contains(alias_name)) {
        pkg.targets.push_back(ExportedTarget{alias_name, info.type, info.aliased_target});
      }
    }

    std::sort(pkg.targets.begin(), pkg.targets.end(),
              [](const ExportedTarget& a, const ExportedTarget& b) { return a.name < b.name; });
    if (!lk.components.empty()) {
      assign_components(pkg.targets, owned_targets, lk.components, component_targets);
    }

    // Why each target cannot be used. A package is broken only when all of them are.
    std::map<std::string, std::string> reasons;
    for (const std::string& target : owned_targets) {
      std::string reason = unusable_target({target}, target_paths, undefined_links);
      if (const auto it = not_loaded.find({wanted_lower, target});
          reason.empty() && it != not_loaded.end()) {
        reason = "target " + target + " links " + it->second + ", which " + owner[it->second] +
                 " defines and " + lk.find + " does not load";
      }
      if (!reason.empty()) {
        reasons.emplace(target, std::move(reason));
      }
    }
    const auto broken_target = [&](const ExportedTarget& target) {
      return reasons.contains(target.alias_of.empty() ? target.name : target.alias_of);
    };
    if (!reasons.empty() && reasons.size() == owned_targets.size()) {
      result.broken.push_back(
          BrokenConfig{lk.find, reasons.begin()->second, std::move(pkg.targets)});
      continue;
    }
    for (const auto& [target, reason] : reasons) {
      BrokenConfig broken{lk.find, reason, {}};
      for (const ExportedTarget& exported : pkg.targets) {
        if (exported.name == target || exported.alias_of == target) {
          broken.targets.push_back(exported);
        }
      }
      result.broken.push_back(std::move(broken));
    }
    std::erase_if(pkg.targets, broken_target);

    // Library targets with no include folder, when the package's config gives its folders in
    // variables: those inside the entry.
    std::vector<std::string> dirs;
    if (const auto vars = include_vars.find(lk.find); vars != include_vars.end()) {
      const fs::path root = resolve_path(abs_prefix);
      for (const std::string& value : vars->second) {
        const fs::path dir(value);
        std::error_code error;
        if (!dir.is_absolute() || !fs::is_directory(dir, error)) {
          continue;
        }
        const fs::path resolved = resolve_path(dir);
        if (is_within(resolved, root)) {
          const std::string rel = resolved.lexically_relative(root).generic_string();
          if (std::find(dirs.begin(), dirs.end(), rel) == dirs.end()) {
            dirs.push_back(rel);
          }
        }
      }
    }
    for (const ExportedTarget& target : pkg.targets) {
      const bool library = target.type == "STATIC_LIBRARY" || target.type == "SHARED_LIBRARY" ||
                           target.type == "UNKNOWN_LIBRARY";
      if (dirs.empty() || !target.alias_of.empty() || !library) {
        continue;
      }
      const auto paths = target_paths.find(target.name);
      const bool has_includes =
          paths != target_paths.end() &&
          std::any_of(paths->second.begin(), paths->second.end(), [](const TargetPathProp& prop) {
            return prop.property.starts_with("INTERFACE_");
          });
      if (!has_includes) {
        result.target_includes.push_back(TargetIncludes{target.name, dirs});
      }
    }
    result.packages.push_back(std::move(pkg));
  }

  return result;
}

void append_findings(Discovery& discovery, const PassResult& pass) {
  for (const auto& [found, all] : {std::pair{&pass.links, &discovery.links},
                                   std::pair{&pass.variables, &discovery.variables}}) {
    for (const LinkItem& link : *found) {
      if (std::find(all->begin(), all->end(), link) == all->end()) {
        all->push_back(link);
      }
    }
  }
  for (const BrokenConfig& unfound : pass.not_found) {
    const auto same = [&](const auto& item) {
      return ascii_lower(item.find) == ascii_lower(unfound.find);
    };
    std::erase_if(discovery.not_found, same);
    discovery.not_found.push_back(unfound);
  }
  for (const TargetIncludes& includes : pass.target_includes) {
    if (std::find(discovery.target_includes.begin(), discovery.target_includes.end(),
                  includes) == discovery.target_includes.end()) {
      discovery.target_includes.push_back(includes);
    }
  }
}

// Text for a CMake quoted argument that holds `text` as one list item.
std::string escaped_item(std::string_view text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '\\' || ch == '"' || ch == '$' || ch == ';') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
  return out;
}

} // namespace

Result<void> write_target_includes(const fs::path& prefix,
                                   const std::vector<TargetIncludes>& includes) {
  const fs::path file = prefix / "lib" / "cmake" / "mud-generated" / "mud-includes.cmake";
  if (includes.empty()) {
    std::error_code error;
    fs::remove(file, error);
    if (error) {
      return fail("cannot remove " + file.string() + ": " + error.message());
    }
    return {};
  }
  std::string text = "# Written by mud: include folders a package of the entry gives in "
                     "variables, for its targets that have none.\n";
  text += "get_filename_component(_mud_prefix \"${CMAKE_CURRENT_LIST_DIR}/../../..\" ABSOLUTE)\n";
  for (const TargetIncludes& item : includes) {
    const std::string target = "\"" + escaped_item(item.target) + "\"";
    std::string dirs;
    for (const std::string& dir : item.dirs) {
      dirs += (dirs.empty() ? "" : ";") + std::string("${_mud_prefix}/") + escaped_item(dir);
    }
    text += "if(TARGET " + target + ")\n";
    text += "  get_target_property(_mud_dirs " + target + " INTERFACE_INCLUDE_DIRECTORIES)\n";
    text += "  if(NOT _mud_dirs)\n";
    text += "    set_property(TARGET " + target + " PROPERTY INTERFACE_INCLUDE_DIRECTORIES \"" +
            dirs + "\")\n";
    text += "  endif()\n";
    text += "endif()\n";
  }
  text += "unset(_mud_dirs)\nunset(_mud_prefix)\n";
  return write_file(file, text);
}

Result<Discovery> discover_targets(const ProbeRequest& request) {
  std::error_code error;
  fs::remove_all(request.work_dir, error);
  if (error) {
    return fail("cannot empty probe folder " + request.work_dir.string() + ": " + os_message(error));
  }
  fs::create_directories(request.work_dir, error);
  if (error) {
    return fail("cannot create probe folder " + request.work_dir.string() + ": " + os_message(error));
  }

  // Step 1: discover installed config and .cps files under the prefix.
  if (request.entry.prefix.empty()) {
    return fail("cannot inspect prefix: path is empty");
  }
  const fs::path abs_prefix = normalize_path(fs::absolute(request.entry.prefix, error));
  if (error) {
    return fail("cannot inspect " + request.entry.prefix.string() + ": " + os_message(error));
  }
  Discovery discovery;
  auto configs = find_config_packages(abs_prefix, discovery.skipped);
  if (!configs) {
    return std::unexpected(configs.error());
  }

  std::unordered_set<std::string> dep_names_lower;
  for (const KnownPackage& dep : request.visible.known) {
    for (const KnownName& kn : dep.names) {
      if (!kn.find.empty()) {
        dep_names_lower.insert(ascii_lower(kn.find));
      }
    }
  }

  std::unordered_set<std::string> module_only_lower;
  for (const KnownName& kn : request.entry.names) {
    if (kn.module_only && !kn.find.empty()) {
      module_only_lower.insert(ascii_lower(kn.find));
    }
  }

  const std::vector<KnownName> entry_names =
      preferred_entry_names(request.entry.name, request.entry.names, module_only_lower);

  std::vector<ProbeLookup> config_lookups;
  for (const DiscoveredConfig& cfg : *configs) {
    const std::string lower = ascii_lower(cfg.find);
    if (module_only_lower.contains(lower) || dep_names_lower.contains(lower)) {
      continue;
    }
    config_lookups.push_back(
        ProbeLookup{cfg.find, /*module_mode=*/false, cfg.config_dir_rel, cfg.config_dir_abs});
  }

  const std::vector<std::string> alias_candidates =
      build_alias_candidates(request.entry, abs_prefix, *configs);

  const auto probe_pass = [&](const ProbeRequest& req, const fs::path& prefix, const fs::path& dir,
                              const std::vector<ProbeLookup>& lookups, auto&&... rest) {
    auto ran = run_probe_pass(req, prefix, dir, lookups, std::forward<decltype(rest)>(rest)...);
    if (ran && ran->python_development) {
      discovery.python_development = true;
    }
    return ran;
  };
  const auto add_broken = [&](BrokenConfig item) {
    const std::string lower = ascii_lower(item.find);
    for (const BrokenConfig& existing : discovery.broken) {
      if (ascii_lower(existing.find) == lower && existing.targets == item.targets) {
        return;
      }
    }
    discovery.broken.push_back(std::move(item));
  };

  // Steps 2-4: probe config packages together; on failure, retry one package at a time.
  if (!config_lookups.empty()) {
    auto batch = probe_pass(request, abs_prefix, request.work_dir / "config", config_lookups,
                            *configs, module_only_lower, entry_names, alias_candidates,
                            /*module_pass=*/false);
    if (!batch) {
      return std::unexpected(batch.error());
    }
    if (batch->exit_code == 0) {
      discovery.packages = std::move(batch->packages);
      append_findings(discovery, *batch);
      for (BrokenConfig& brk : batch->broken) {
        add_broken(std::move(brk));
      }
    } else if (config_lookups.size() == 1) {
      add_broken(BrokenConfig{config_lookups[0].find, std::move(batch->error_excerpt), {}});
    } else {
      for (std::size_t i = 0; i < config_lookups.size(); ++i) {
        const std::vector<ProbeLookup> single = {config_lookups[i]};
        auto one = probe_pass(request, abs_prefix,
                              request.work_dir / ("config-" + std::to_string(i)), single,
                              *configs, module_only_lower, entry_names, alias_candidates,
                              /*module_pass=*/false);
        if (!one) {
          return std::unexpected(one.error());
        }
        if (one->exit_code != 0) {
          add_broken(BrokenConfig{config_lookups[i].find, std::move(one->error_excerpt), {}});
        } else {
          append_findings(discovery, *one);
          for (ExportedPackage& pkg : one->packages) {
            discovery.packages.push_back(std::move(pkg));
          }
          for (BrokenConfig& brk : one->broken) {
            add_broken(std::move(brk));
          }
        }
      }
    }
  }

  // Step 5: a config package that fails, is not found or defines no target when looked up alone
  // may need components (SFML stops without any): look it up with those the setting names, else those
  // its folder names.
  const auto merge_pass = [&](PassResult& pass) {
    append_findings(discovery, pass);
    for (ExportedPackage& pkg : pass.packages) {
      discovery.packages.push_back(std::move(pkg));
    }
    for (BrokenConfig& brk : pass.broken) {
      add_broken(std::move(brk));
    }
  };
  for (std::size_t i = 0; i < config_lookups.size(); ++i) {
    ProbeLookup lookup = config_lookups[i];
    const std::string lower = ascii_lower(lookup.find);
    const auto same = [&](const auto& item) { return ascii_lower(item.find) == lower; };
    const auto with_targets = [&](const auto& item) { return same(item) && !item.targets.empty(); };
    const bool loaded = std::ranges::any_of(discovery.packages, with_targets) ||
                        std::ranges::any_of(discovery.broken, with_targets);
    lookup.components = request.components.empty()
                            ? component_candidates(lookup.config_dir_abs, lookup.find)
                            : request.components;
    if (loaded || lookup.components.empty()) {
      continue;
    }
    const fs::path dir = request.work_dir / ("components-" + std::to_string(i));
    auto pass = probe_pass(request, abs_prefix, dir, {lookup}, *configs, module_only_lower,
                           entry_names, alias_candidates, /*module_pass=*/false);
    if (!pass) {
      return std::unexpected(pass.error());
    }
    if (pass->exit_code != 0 && lookup.components.size() > 1) {
      // One of them stops the configure: keep those that load alone, and try those together.
      std::vector<std::string> usable;
      for (std::size_t c = 0; c < lookup.components.size(); ++c) {
        ProbeLookup one = lookup;
        one.components = {lookup.components[c]};
        auto alone = probe_pass(request, abs_prefix, dir.string() + "-" + std::to_string(c),
                                {one}, *configs, module_only_lower, entry_names,
                                alias_candidates, /*module_pass=*/false);
        if (!alone) {
          return std::unexpected(alone.error());
        }
        if (alone->exit_code == 0) {
          usable.push_back(lookup.components[c]);
        }
      }
      if (usable.empty()) {
        continue;
      }
      lookup.components = std::move(usable);
      pass = probe_pass(request, abs_prefix, dir.string() + "-usable", {lookup}, *configs,
                        module_only_lower, entry_names, alias_candidates,
                        /*module_pass=*/false);
      if (!pass) {
        return std::unexpected(pass.error());
      }
    }
    const bool found =
        pass->exit_code == 0 &&
        (std::any_of(pass->packages.begin(), pass->packages.end(), with_targets) ||
         std::any_of(pass->broken.begin(), pass->broken.end(), with_targets));
    if (found) {
      std::erase_if(discovery.packages, same);
      std::erase_if(discovery.broken, same);
      merge_pass(*pass);
    }
  }

  // Step 6: probe `find` names that no config file answered, in Module mode.
  std::unordered_set<std::string> answered_lower;
  for (const ExportedPackage& pkg : discovery.packages) {
    answered_lower.insert(ascii_lower(pkg.find));
  }

  std::vector<ProbeLookup> module_lookups;
  for (const KnownName& kn : entry_names) {
    const std::string lower = ascii_lower(kn.find);
    if (answered_lower.contains(lower) || dep_names_lower.contains(lower)) {
      continue;
    }
    module_lookups.push_back(ProbeLookup{kn.find, /*module_mode=*/true, std::string{}, {}});
  }

  if (!module_lookups.empty()) {
    auto mod_batch = probe_pass(request, abs_prefix, request.work_dir / "module",
                                module_lookups, *configs, module_only_lower, entry_names,
                                alias_candidates, /*module_pass=*/true);
    if (!mod_batch) {
      return std::unexpected(mod_batch.error());
    }
    if (mod_batch->exit_code == 0) {
      append_findings(discovery, *mod_batch);
      for (ExportedPackage& pkg : mod_batch->packages) {
        discovery.packages.push_back(std::move(pkg));
      }
      for (BrokenConfig& brk : mod_batch->broken) {
        add_broken(std::move(brk));
      }
    } else if (module_lookups.size() > 1) {
      for (std::size_t i = 0; i < module_lookups.size(); ++i) {
        const std::vector<ProbeLookup> single = {module_lookups[i]};
        auto one = probe_pass(request, abs_prefix,
                              request.work_dir / ("module-" + std::to_string(i)), single,
                              *configs, module_only_lower, entry_names, alias_candidates,
                              /*module_pass=*/true);
        if (!one) {
          return std::unexpected(one.error());
        }
        if (one->exit_code == 0) {
          append_findings(discovery, *one);
          for (ExportedPackage& pkg : one->packages) {
            discovery.packages.push_back(std::move(pkg));
          }
          for (BrokenConfig& brk : one->broken) {
            add_broken(std::move(brk));
          }
        }
      }
    }
  }

  // One found after all, with components or in Module mode, is not missing.
  std::erase_if(discovery.not_found, [&](const BrokenConfig& unfound) {
    const auto same = [&](const auto& item) {
      return ascii_lower(item.find) == ascii_lower(unfound.find);
    };
    return std::any_of(discovery.packages.begin(), discovery.packages.end(), same) ||
           std::any_of(discovery.broken.begin(), discovery.broken.end(), same);
  });
  std::sort(discovery.packages.begin(), discovery.packages.end(),
            [](const ExportedPackage& a, const ExportedPackage& b) {
              if (a.module_mode != b.module_mode) {
                return !a.module_mode;
              }
              return a.find < b.find;
            });
  std::sort(discovery.broken.begin(), discovery.broken.end(),
            [](const BrokenConfig& a, const BrokenConfig& b) { return a.find < b.find; });

  // One that loads after all, with components.
  std::erase_if(discovery.not_found, [&](const BrokenConfig& unfound) {
    return std::ranges::any_of(discovery.packages, [&](const ExportedPackage& package) {
      return ascii_lower(package.find) == ascii_lower(unfound.find);
    });
  });
  return discovery;
}

} // namespace mud
