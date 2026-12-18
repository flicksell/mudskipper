// Leak checks, shared-library detection and pkg-config directory discovery.
// See docs/contracts/interception.md ("Leak checks", "Target discovery") and
// docs/contracts/toolchain.md ("Roots").
#include "inspect/inspect.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "nlohmann/json.hpp"
#include "util/fs.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// toolchain.md, "Search restrictions": subtracted from platform roots because
// toolchain::platform_roots returns Linux base folders without subtracting them.
constexpr std::array<std::string_view, 4> kIgnoredPrefixes = {
    "/usr/local",
    "/opt/homebrew",
    "/opt/local",
    "/home/linuxbrew/.linuxbrew",
};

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

fs::path strip_trailing(fs::path path) {
  while (path.has_relative_path() && (path.filename().empty() || path.filename() == ".")) {
    path = path.parent_path();
  }
  return path;
}

fs::path normalize_path(const fs::path& path) {
  if (path.empty()) {
    return {};
  }
  return strip_trailing(path.lexically_normal());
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
  return strip_trailing(std::move(resolved));
}

// Component-wise prefix check on already-normalized paths.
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

void add_root_variants(std::vector<fs::path>& out, const fs::path& raw) {
  if (raw.empty()) {
    return;
  }
  const fs::path normalized = normalize_path(raw);
  if (!normalized.empty() && std::find(out.begin(), out.end(), normalized) == out.end()) {
    out.push_back(normalized);
  }
  const fs::path resolved = resolve_path(raw);
  if (!resolved.empty() && std::find(out.begin(), out.end(), resolved) == out.end()) {
    out.push_back(resolved);
  }
}

enum class RootKind { outside, allowed, platform };

// Matches paths against allowed and platform roots, applying symlink resolution and
// subtracting the ignored prefixes from platform roots.
class RootMatcher {
public:
  explicit RootMatcher(const Roots& roots) {
    for (const fs::path& root : roots.allowed) {
      add_root_variants(allowed_, root);
    }
    for (const fs::path& root : roots.platform) {
      add_root_variants(platform_, root);
    }
    for (const std::string_view ignored : kIgnoredPrefixes) {
      add_root_variants(ignored_, fs::path(ignored));
    }
  }

  RootKind classify(const fs::path& path) const {
    const std::string key = path.string();
    if (const auto it = cache_.find(key); it != cache_.end()) {
      return it->second;
    }

    const fs::path normalized = normalize_path(path);
    const fs::path resolved = resolve_path(path);

    const auto matches_any = [&](const std::vector<fs::path>& list) {
      for (const fs::path& root : list) {
        if (is_within(normalized, root) || is_within(resolved, root)) {
          return true;
        }
      }
      return false;
    };

    bool matched_ignored = false;
    bool allowed_under_ignored = true;
    for (const fs::path* candidate : {&normalized, &resolved}) {
      for (const fs::path& ignored : ignored_) {
        if (!is_within(*candidate, ignored)) {
          continue;
        }
        matched_ignored = true;
        bool covered_by_specific_allowed = false;
        for (const fs::path& allowed : allowed_) {
          if (is_within(*candidate, allowed) && is_within(allowed, ignored) && allowed != ignored) {
            covered_by_specific_allowed = true;
            break;
          }
        }
        if (!covered_by_specific_allowed) {
          allowed_under_ignored = false;
          break;
        }
      }
      if (!allowed_under_ignored) {
        break;
      }
    }

    RootKind result = RootKind::outside;
    if (matched_ignored) {
      if (allowed_under_ignored) {
        result = RootKind::allowed;
      }
    } else if (matches_any(allowed_)) {
      result = RootKind::allowed;
    } else if (matches_any(platform_)) {
      result = RootKind::platform;
    }
    cache_.emplace(key, result);
    return result;
  }

private:
  std::vector<fs::path> allowed_;
  std::vector<fs::path> platform_;
  std::vector<fs::path> ignored_;
  mutable std::unordered_map<std::string, RootKind> cache_;
};

bool is_all_digits(std::string_view text) {
  if (text.empty()) {
    return false;
  }
  for (const char ch : text) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}

bool is_framework_dirname(std::string_view dirname) {
  const std::string lower = ascii_lower(dirname);
  return lower.size() > 10 && lower.ends_with(".framework");
}

bool has_framework_component(const fs::path& path) {
  for (const fs::path& part : path.parent_path()) {
    if (is_framework_dirname(part.string())) {
      return true;
    }
  }
  return false;
}

// Library paths: files inside a `*.framework/` bundle, filenames containing `.so.` (including
// non-numeric version suffixes), or filenames ending in .a, .so, .dylib, .tbd, .lib, .dll
// (ignoring trailing numeric version suffixes).
bool is_library_path(const fs::path& path) {
  if (has_framework_component(path)) {
    return true;
  }
  std::string name = ascii_lower(path.filename().string());
  if (name.find(".so.") != std::string::npos) {
    return true;
  }
  while (true) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || !is_all_digits(std::string_view(name).substr(dot + 1))) {
      break;
    }
    name.resize(dot);
  }
  constexpr std::array<std::string_view, 6> kSuffixes = {
      ".a", ".so", ".dylib", ".tbd", ".lib", ".dll",
  };
  for (const std::string_view suffix : kSuffixes) {
    if (name.ends_with(suffix)) {
      return true;
    }
  }
  return false;
}

bool is_executable_regular_file(const fs::path& path) {
  std::error_code error;
  const fs::file_status st = fs::status(path, error);
  if (error || !fs::is_regular_file(st)) {
    return false;
  }
#ifndef _WIN32
  return access(path.c_str(), X_OK) == 0;
#else
  const fs::perms p = st.permissions();
  return (p & (fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec)) !=
         fs::perms::none;
#endif
}

bool is_tool_executable(const fs::path& path) {
  if (!is_executable_regular_file(path)) {
    return false;
  }
  if (is_library_path(path)) {
    return false;
  }
  const fs::path resolved = resolve_path(path);
  if (resolved != path && is_library_path(resolved)) {
    return false;
  }
  return true;
}

std::string_view strip_cr(std::string_view line) {
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  return line;
}

bool is_path_start_delimiter(char ch) {
  return ch == ' ' || ch == '\t' || ch == '"' || ch == '\'' || ch == ';' || ch == '(' ||
         ch == '[' || ch == ',' || ch == '=' || ch == ':';
}

bool is_path_end_delimiter(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '"' || ch == '\'' ||
         ch == ';' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' ||
         ch == '}' || ch == '<' || ch == '>' || ch == ',' || ch == '=' || ch == ':';
}

// Checks whether text[pos] == '/' begins a standalone absolute path.
bool is_absolute_path_start(std::string_view text, std::size_t pos) {
  if (pos >= text.size() || text[pos] != '/') {
    return false;
  }
  // Reject double slashes (e.g. "https://..." or "// comment").
  if (pos + 1 < text.size() && text[pos + 1] == '/') {
    return false;
  }
  if (pos == 0) {
    return true;
  }
  const char prev = text[pos - 1];
  if (is_path_start_delimiter(prev)) {
    return true;
  }
  // Compiler and linker flags with no space before the path: -I/path, -L/path, -F/path.
  if (pos >= 2 && text[pos - 2] == '-' && (prev == 'I' || prev == 'L' || prev == 'F') &&
      (pos == 2 || is_path_start_delimiter(text[pos - 3]))) {
    return true;
  }
  return false;
}

bool exists_non_root_absolute(const fs::path& path) {
  if (!path.is_absolute() || !path.has_relative_path()) {
    return false;
  }
  std::error_code error;
  return fs::exists(path, error) && !error;
}

// Extracts candidate absolute paths from a plain span (tokens separated by delimiters).
void scan_tokens_for_paths(std::string_view text, std::vector<fs::path>& out) {
  std::size_t i = 0;
  while (i < text.size()) {
    if (text[i] != '/') {
      ++i;
      continue;
    }
    // Skip runs of multiple slashes ("//...") so URLs and comments are not split mid-run.
    if (i + 1 < text.size() && text[i + 1] == '/') {
      while (i < text.size() && text[i] == '/') {
        ++i;
      }
      continue;
    }
    if (!is_absolute_path_start(text, i)) {
      ++i;
      continue;
    }
    std::size_t end = i + 1;
    while (end < text.size() && !is_path_end_delimiter(text[end])) {
      ++end;
    }
    const std::string_view token = text.substr(i, end - i);
    if (token.size() > 1) {
      out.emplace_back(token);
    }
    i = end;
  }
}

// Extracts candidate absolute paths from a quoted string (which may hold a path containing spaces,
// a CMake `;`-separated list, or compiler/linker flags).
void scan_string_value_for_paths(std::string_view value, std::vector<fs::path>& out) {
  std::size_t begin = 0;
  while (begin <= value.size()) {
    const std::size_t semi = value.find(';', begin);
    const std::size_t end = semi == std::string_view::npos ? value.size() : semi;
    const std::string_view part = value.substr(begin, end - begin);
    if (part.size() > 1 && part[0] == '/' && part[1] != '/') {
      const fs::path whole(part);
      if (exists_non_root_absolute(whole)) {
        out.push_back(whole);
      } else {
        scan_tokens_for_paths(part, out);
      }
    } else if (!part.empty()) {
      scan_tokens_for_paths(part, out);
    }
    if (semi == std::string_view::npos) {
      break;
    }
    begin = semi + 1;
  }
}

// Unescapes a CMake/shell double-quoted string segment, preserving paths intact.
void scan_text_file_for_paths(std::string_view content, bool strip_hash_comments,
                              bool allow_single_quote, std::vector<fs::path>& out) {
  while (!content.empty()) {
    const std::size_t nl = content.find('\n');
    const std::string_view line =
        strip_cr(nl == std::string_view::npos ? content : content.substr(0, nl));
    content.remove_prefix(nl == std::string_view::npos ? content.size() : nl + 1);

    std::size_t i = 0;
    std::size_t plain_begin = 0;
    while (i < line.size()) {
      if (strip_hash_comments && line[i] == '#') {
        scan_tokens_for_paths(line.substr(plain_begin, i - plain_begin), out);
        plain_begin = line.size();
        i = line.size();
        break;
      }
      if (line[i] == '"' || (allow_single_quote && line[i] == '\'')) {
        scan_tokens_for_paths(line.substr(plain_begin, i - plain_begin), out);
        const char quote = line[i];
        ++i;
        std::string unescaped;
        while (i < line.size() && line[i] != quote) {
          if (quote == '"' && line[i] == '\\' && i + 1 < line.size()) {
            const char next = line[i + 1];
            if (next == '"' || next == '\\' || next == '$' || next == ';') {
              unescaped.push_back(next);
              i += 2;
              continue;
            }
          }
          unescaped.push_back(line[i]);
          ++i;
        }
        if (i < line.size() && line[i] == quote) {
          ++i;
        }
        scan_string_value_for_paths(unescaped, out);
        plain_begin = i;
        continue;
      }
      ++i;
    }
    if (plain_begin < line.size()) {
      scan_tokens_for_paths(line.substr(plain_begin), out);
    }
  }
}

void scan_json_for_paths(const nlohmann::json& node, std::vector<fs::path>& out) {
  if (node.is_string()) {
    scan_string_value_for_paths(node.get_ref<const std::string&>(), out);
  } else if (node.is_array()) {
    for (const nlohmann::json& item : node) {
      scan_json_for_paths(item, out);
    }
  } else if (node.is_object()) {
    for (const auto& [key, val] : node.items()) {
      (void)key;
      scan_json_for_paths(val, out);
    }
  }
}

bool is_shared_library_filename(std::string_view filename) {
  const std::string lower = ascii_lower(filename);
  if (lower.size() > 6 && lower.ends_with(".dylib")) {
    return true;
  }
  if (lower.size() > 3 && lower.ends_with(".so")) {
    return true;
  }
  if (lower.size() > 4 && lower.ends_with(".dll")) {
    return true;
  }
  const std::size_t so_dot = lower.find(".so.");
  if (so_dot != std::string::npos && so_dot > 0 && so_dot + 4 < lower.size()) {
    return true;
  }
  return false;
}

Result<fs::path> require_existing_dir(const fs::path& prefix) {
  std::error_code error;
  if (!fs::exists(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "folder does not exist"));
  }
  if (!fs::is_directory(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "it is not a folder"));
  }
  return normalize_path(prefix);
}

} // namespace

CacheFindings check_cache(std::string_view cache_text, const Roots& roots) {
  CacheFindings findings;
  const RootMatcher matcher(roots);
  std::set<std::pair<std::string, std::string>> seen_leaks;
  std::set<std::pair<std::string, std::string>> seen_tools;
  std::set<std::pair<std::string, std::string>> seen_system;

  while (!cache_text.empty()) {
    const std::size_t nl = cache_text.find('\n');
    const std::string_view line =
        strip_cr(nl == std::string_view::npos ? cache_text : cache_text.substr(0, nl));
    cache_text.remove_prefix(nl == std::string_view::npos ? cache_text.size() : nl + 1);

    if (line.empty() || line[0] == '#' || line[0] == '/' || line[0] == ' ' || line[0] == '\t') {
      continue;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }
    const std::string_view lhs = line.substr(0, eq);
    const std::size_t colon = lhs.rfind(':');
    if (colon == std::string_view::npos || colon == 0) {
      continue;
    }
    const std::string_view key = lhs.substr(0, colon);
    const std::string_view type = lhs.substr(colon + 1);
    if (type != "FILEPATH" && type != "PATH") {
      continue;
    }

    const std::string_view value = line.substr(eq + 1);
    std::size_t begin = 0;
    while (begin <= value.size()) {
      const std::size_t semi = value.find(';', begin);
      const std::size_t end = semi == std::string_view::npos ? value.size() : semi;
      const std::string_view item = value.substr(begin, end - begin);
      if (!item.empty()) {
        const fs::path path(item);
        std::error_code error;
        if (path.is_absolute() && fs::exists(path, error) && !error) {
          const RootKind kind = matcher.classify(path);
          if (kind == RootKind::allowed) {
            // Allowed root: nothing reported.
          } else if (is_tool_executable(path)) {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_tools.emplace(entry, path_str).second) {
              findings.tools_used.push_back(PathNote{entry, path_str});
            }
          } else if (kind == RootKind::platform) {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_system.emplace(entry, path_str).second) {
              findings.system_paths.push_back(PathNote{entry, path_str});
            }
          } else {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_leaks.emplace(entry, path_str).second) {
              findings.leaks.push_back(Leak{entry, path});
            }
          }
        }
      }
      if (semi == std::string_view::npos) {
        break;
      }
      begin = semi + 1;
    }
  }

  return findings;
}

std::vector<Leak> check_headers(std::string_view ninja_deps_text,
                                const std::filesystem::path& build_dir, const Roots& roots) {
  std::vector<Leak> leaks;
  const RootMatcher matcher(roots);
  std::unordered_set<std::string> seen_headers;
  std::string current_object;

  while (!ninja_deps_text.empty()) {
    const std::size_t nl = ninja_deps_text.find('\n');
    const std::string_view line = strip_cr(
        nl == std::string_view::npos ? ninja_deps_text : ninja_deps_text.substr(0, nl));
    ninja_deps_text.remove_prefix(
        nl == std::string_view::npos ? ninja_deps_text.size() : nl + 1);

    if (line.empty()) {
      current_object.clear();
      continue;
    }

    if (line[0] == ' ' || line[0] == '\t') {
      const std::size_t start = line.find_first_not_of(" \t");
      if (start == std::string_view::npos) {
        continue;
      }
      const std::string_view dep = line.substr(start);
      const fs::path raw_path(dep);
      fs::path full_path;
      fs::path reported_path;
      if (raw_path.is_absolute()) {
        full_path = raw_path;
        reported_path = raw_path;
      } else {
        if (build_dir.empty()) {
          continue;
        }
        full_path = build_dir / raw_path;
        reported_path = normalize_path(full_path);
      }
      const RootKind kind = matcher.classify(full_path);
      if (kind == RootKind::outside) {
        const std::string norm_key = normalize_path(full_path).generic_string();
        if (seen_headers.insert(norm_key).second) {
          leaks.push_back(Leak{current_object, std::move(reported_path)});
        }
      }
      continue;
    }

    // Non-indented line: "<object>: #deps <N>, deps mtime <T> (VALID)" or "<object>: deps not found".
    std::size_t colon = line.find(": #deps ");
    if (colon == std::string_view::npos) {
      colon = line.find(": deps not found");
    }
    if (colon == std::string_view::npos) {
      colon = line.find(": ");
    }
    if (colon == std::string_view::npos) {
      colon = line.rfind(':');
    }
    if (colon != std::string_view::npos) {
      current_object = std::string(line.substr(0, colon));
    } else {
      current_object = std::string(line);
    }
  }

  return leaks;
}

Result<std::vector<Leak>> check_installed_files(const std::filesystem::path& prefix,
                                                const Roots& roots) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::vector<fs::path> files;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    const std::string ext = ascii_lower(it->path().extension().string());
    if (ext == ".cmake" || ext == ".pc" || ext == ".cps") {
      files.push_back(it->path());
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
    return generic_relative(a, *root) < generic_relative(b, *root);
  });

  const RootMatcher matcher(roots);
  std::vector<Leak> leaks;

  for (const fs::path& file : files) {
    auto content = read_file(file);
    if (!content) {
      return std::unexpected(content.error());
    }

    std::vector<fs::path> candidates;
    const std::string ext = ascii_lower(file.extension().string());
    if (ext == ".cps") {
      const nlohmann::json parsed = nlohmann::json::parse(*content, nullptr, false);
      if (!parsed.is_discarded()) {
        scan_json_for_paths(parsed, candidates);
      } else {
        scan_text_file_for_paths(*content, false, false, candidates);
      }
    } else {
      scan_text_file_for_paths(*content, true, ext == ".pc", candidates);
    }

    const std::string where = generic_relative(file, *root);
    std::unordered_set<std::string> seen_in_file;
    for (const fs::path& candidate : candidates) {
      if (!exists_non_root_absolute(candidate)) {
        continue;
      }
      if (matcher.classify(candidate) == RootKind::outside) {
        const std::string norm_key = normalize_path(candidate).generic_string();
        if (seen_in_file.insert(norm_key).second) {
          leaks.push_back(Leak{where, candidate});
        }
      }
    }
  }

  return leaks;
}

Result<std::vector<std::string>> find_shared_libraries(const std::filesystem::path& prefix) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::vector<std::string> found;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code st_error;
    const fs::file_status st = it->symlink_status(st_error);
    if (st_error || fs::is_symlink(st)) {
      continue;
    }
    const std::string filename = it->path().filename().string();
    if (fs::is_directory(st)) {
      if (is_framework_dirname(filename)) {
        found.push_back(generic_relative(it->path(), *root));
        it.disable_recursion_pending();
      }
      continue;
    }
    if (fs::is_regular_file(st) && is_shared_library_filename(filename)) {
      found.push_back(generic_relative(it->path(), *root));
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  std::sort(found.begin(), found.end());
  return found;
}

Result<std::vector<std::string>> find_pkgconfig_dirs(const std::filesystem::path& prefix) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::set<std::string> dirs;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    if (ascii_lower(it->path().extension().string()) == ".pc") {
      dirs.insert(generic_relative(it->path().parent_path(), *root));
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  return std::vector<std::string>(dirs.begin(), dirs.end());
}

} // namespace mud
