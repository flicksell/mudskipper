#include "store/store.hpp"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "nlohmann/json.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"

namespace mud {
namespace fs = std::filesystem;
namespace {

constexpr std::string_view meta_file_name = ".mud-meta.json";
constexpr std::string_view stage_marker = ".tmp-";

std::string folder_name(std::string_view name, std::string_view key) {
  return std::string(name) + "-" + short_key(key);
}

fs::path meta_path(const Layout& layout, std::string_view name, std::string_view key) {
  return layout.entry_dir(name, key) / meta_file_name;
}

bool present(const fs::path& path) {
  std::error_code ignored;
  return fs::exists(fs::symlink_status(path, ignored));
}

// Why `path` is not one of this user's own files or folders, or empty when it is.
std::string not_own(const fs::path& path) {
  std::error_code error;
  if (fs::is_symlink(fs::symlink_status(path, error))) {
    return "is a symbolic link";
  }
#ifndef _WIN32
  struct stat info {};
  if (::lstat(path.c_str(), &info) == 0 && info.st_uid != ::geteuid()) {
    return "belongs to another user";
  }
#endif
  return {};
}

Result<void> remove_folder(const fs::path& path) {
  if (const std::error_code error = remove_tree(path)) {
    return fail("cannot remove " + path.string() + ": " + os_message(error));
  }
  return {};
}

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return getpid();
#endif
}

// True unless the process is known to be gone: a folder is never removed on a doubt.
bool process_running(long pid) {
#ifdef _WIN32
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (process == nullptr) {
    return GetLastError() != ERROR_INVALID_PARAMETER;
  }
  DWORD code = 0;
  const bool running = GetExitCodeProcess(process, &code) == 0 || code == STILL_ACTIVE;
  CloseHandle(process);
  return running;
#else
  return kill(static_cast<pid_t>(pid), 0) == 0 || errno != ESRCH;
#endif
}

// The process id in a staging folder's name, `<anything>.tmp-<pid>`.
std::optional<long> stage_pid(const std::string& name) {
  const std::size_t at = name.rfind(stage_marker);
  if (at == std::string::npos) {
    return std::nullopt;
  }
  const std::string digits = name.substr(at + stage_marker.size());
  if (digits.empty() || digits.size() > 9 ||
      !std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    return std::nullopt;
  }
  const long pid = std::stol(digits);
  return pid > 0 ? std::optional<long>(pid) : std::nullopt;
}

fs::path normalize_absolute(const fs::path& path) {
  std::error_code error;
  const fs::path absolute = fs::absolute(path, error);
  fs::path normal = (error ? path : absolute).lexically_normal();
  while (normal.has_relative_path() && !normal.parent_path().empty() &&
         (normal.filename().empty() || normal.filename() == ".")) {
    normal = normal.parent_path();
  }
  return normal;
}

// Every file, link or other non-folder under `root`, sorted.
std::vector<fs::path> files_under(const fs::path& root) {
  std::vector<fs::path> files;
  std::error_code error;
  for (fs::recursive_directory_iterator it(root, error), end; !error && it != end;
       it.increment(error)) {
    if (!it->is_directory(error) || it->is_symlink(error)) {
      files.push_back(it->path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

// ------------------------------------------------------------------ metadata JSON helpers

using Json = nlohmann::ordered_json;

std::string dump(const nlohmann::json& json) {
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

// Reads a JSON object's fields, remembering the first problem.
class Reader {
public:
  std::string problem;

  const Json* field(const Json& object, const char* key, Json::value_t type, bool required = true) {
    const auto it = object.find(key);
    if (it == object.end()) {
      if (required) {
        note(std::string("missing field `") + key + "`");
      }
      return nullptr;
    }
    const bool matches = type == Json::value_t::number_integer ? it->is_number_integer()
                                                                : it->type() == type;
    if (!matches) {
      note(std::string("field `") + key + "` has the wrong type");
      return nullptr;
    }
    return &*it;
  }

  std::string string(const Json& object, const char* key, bool required = true) {
    const Json* value = field(object, key, Json::value_t::string, required);
    return value != nullptr ? value->get<std::string>() : std::string();
  }

  std::vector<std::string> strings(const Json& object, const char* key) {
    std::vector<std::string> out;
    if (const Json* list = field(object, key, Json::value_t::array)) {
      for (const Json& item : *list) {
        if (!item.is_string()) {
          note(std::string("field `") + key + "` must hold strings");
          break;
        }
        out.push_back(item.get<std::string>());
      }
    }
    return out;
  }

  std::map<std::string, std::string> string_map(const Json& object, const char* key) {
    std::map<std::string, std::string> out;
    if (const Json* map = field(object, key, Json::value_t::object)) {
      for (const auto& [name, value] : map->items()) {
        if (!value.is_string()) {
          note(std::string("field `") + key + "` must map to strings");
          break;
        }
        out.emplace(name, value.get<std::string>());
      }
    }
    return out;
  }

  // The objects of an array field, each read by `read`.
  template <class T, class Read>
  std::vector<T> objects(const Json& object, const char* key, Read read, bool required = true) {
    std::vector<T> out;
    if (const Json* list = field(object, key, Json::value_t::array, required)) {
      for (const Json& item : *list) {
        if (!item.is_object()) {
          note(std::string("field `") + key + "` must hold objects");
          break;
        }
        out.push_back(read(item));
      }
    }
    return out;
  }

  void note(std::string text) {
    if (problem.empty()) {
      problem = std::move(text);
    }
  }
};

Json path_notes_json(const std::vector<PathNote>& notes) {
  Json list = Json::array();
  for (const PathNote& note : notes) {
    list.push_back(Json{{"entry", note.entry}, {"path", note.path}});
  }
  return list;
}

nlohmann::json key_object(const KeyInput& input) {
  const auto sorted = [](std::vector<std::string> names) {
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    return names;
  };
  // nlohmann::json keeps object keys sorted; an empty map is written as {}, an empty list as [].
  nlohmann::json object{
      {"mud_abi", mud_abi},
      {"name", input.name},
      {"source", input.source},
      {"subdir", input.subdir},
      {"options", input.options},
      {"find", sorted(input.find)},
      {"module_only", sorted(input.module_only)},
      {"find_variables", input.find_variables},
      {"vendor", input.vendor},
      {"profile", input.profile},
      {"deps", input.deps},
  };
  if (!input.recipe.empty()) {
    object["build"] = nlohmann::json::parse(input.recipe, nullptr, false);
  }
  // Only when set, so that the key of every entry without it stays what it was.
  if (!input.components.empty()) {
    object["components"] = sorted(input.components);
  }
  // The same: a build that trimming changed nothing in is the build it was before.
  if (input.trimmed && !input.trimmed->empty()) {
    object["trimmed"] = *input.trimmed;
  }
  return object;
}

} // namespace

// ---------------------------------------------------------------------------- build key

std::string build_key_json(const KeyInput& input) { return dump(key_object(input)); }

std::string build_key(const KeyInput& input) { return sha256_hex(build_key_json(input)); }

std::string resolution_id(const KeyInput& input) {
  nlohmann::json object = key_object(input);
  object.erase("deps");
  // What was trimmed is found with the dependencies and recorded with them; whether trimming is
  // on is known before, and a record written without it is never used with it.
  object.erase("trimmed");
  if (input.trimmed) {
    object["trim"] = true;
  }
  return sha256_hex(dump(object));
}

// ---------------------------------------------------------------------------- metadata

namespace {

Json targets_json(const std::vector<ExportedTarget>& targets) {
  Json list = Json::array();
  for (const ExportedTarget& target : targets) {
    Json item{{"name", target.name}, {"type", target.type}};
    if (!target.alias_of.empty()) {
      item["alias_of"] = target.alias_of;
    }
    if (!target.component.empty()) {
      item["component"] = target.component;
    }
    list.push_back(std::move(item));
  }
  return list;
}

} // namespace

std::string meta_json(const EntryMeta& meta) {
  Json packages = Json::array();
  for (const ExportedPackage& package : meta.packages) {
    packages.push_back(Json{{"find", package.find},
                            {"mode", package.module_mode ? "module" : "config"},
                            {"config_dir", package.config_dir},
                            {"targets", targets_json(package.targets)}});
  }
  Json broken = Json::array();
  for (const BrokenConfig& config : meta.broken_configs) {
    Json item{{"find", config.find}, {"error", config.error}};
    if (!config.targets.empty()) {
      item["targets"] = targets_json(config.targets);
    }
    broken.push_back(std::move(item));
  }
  Json json{
      {"name", meta.name},
      {"version", meta.version},
      {"key", meta.key},
      {"source", meta.source},
      {"deps", meta.deps},
      {"packages", std::move(packages)},
      {"broken_configs", std::move(broken)},
      {"default_targets", meta.default_targets},
      {"optional_not_found", meta.optional_not_found},
      {"vendored", meta.vendored},
      {"tools_used", path_notes_json(meta.tools_used)},
      {"system_paths", path_notes_json(meta.system_paths)},
      {"pkgconfig_dirs", meta.pkgconfig_dirs},
  };
  if (!meta.own_lookups.empty()) {
    json["own_lookups"] = meta.own_lookups;
  }
  if (!meta.unresolved_requires.empty()) {
    Json unresolved = Json::array();
    for (const UnresolvedRequire& require : meta.unresolved_requires) {
      unresolved.push_back(Json{{"file", require.file}, {"module", require.module}});
    }
    json["unresolved_requires"] = std::move(unresolved);
  }
  if (meta.generated) {
    json["generated"] = Json{{"find", meta.generated->find},
                             {"from", meta.generated->from},
                             {"files", meta.generated->files}};
  }
  return json.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

Result<EntryMeta> parse_meta(std::string_view json_text) {
  const Json json = Json::parse(json_text, nullptr, false);
  if (json.is_discarded() || !json.is_object()) {
    return fail("invalid entry metadata: not a JSON object");
  }
  Reader read;
  EntryMeta meta;
  meta.name = read.string(json, "name");
  meta.version = read.string(json, "version");
  meta.key = read.string(json, "key");
  meta.source = read.string(json, "source");
  meta.deps = read.string_map(json, "deps");
  const auto read_target = [&](const Json& target) {
    return ExportedTarget{read.string(target, "name"), read.string(target, "type"),
                          read.string(target, "alias_of", false),
                          read.string(target, "component", false)};
  };
  meta.packages = read.objects<ExportedPackage>(json, "packages", [&](const Json& item) {
    ExportedPackage package;
    package.find = read.string(item, "find");
    const std::string mode = read.string(item, "mode");
    if (mode != "config" && mode != "module" && read.problem.empty()) {
      read.note("package mode `" + mode + "` is neither `config` nor `module`");
    }
    package.module_mode = mode == "module";
    package.config_dir = read.string(item, "config_dir");
    package.targets = read.objects<ExportedTarget>(item, "targets", read_target);
    return package;
  });
  meta.broken_configs = read.objects<BrokenConfig>(json, "broken_configs", [&](const Json& item) {
    BrokenConfig config{read.string(item, "find"), read.string(item, "error"), {}};
    if (item.contains("targets")) {
      config.targets = read.objects<ExportedTarget>(item, "targets", read_target);
    }
    return config;
  });
  meta.default_targets = read.strings(json, "default_targets");
  meta.optional_not_found = read.strings(json, "optional_not_found");
  if (json.contains("own_lookups")) {
    meta.own_lookups = read.strings(json, "own_lookups");
  }
  meta.vendored = read.strings(json, "vendored");
  const auto path_note = [&](const Json& item) {
    return PathNote{read.string(item, "entry"), read.string(item, "path")};
  };
  meta.tools_used = read.objects<PathNote>(json, "tools_used", path_note);
  meta.system_paths = read.objects<PathNote>(json, "system_paths", path_note);
  meta.pkgconfig_dirs = read.strings(json, "pkgconfig_dirs");
  meta.unresolved_requires = read.objects<UnresolvedRequire>(
      json, "unresolved_requires",
      [&](const Json& item) {
        return UnresolvedRequire{read.string(item, "file"), read.string(item, "module")};
      },
      false);
  if (const Json* generated = read.field(json, "generated", Json::value_t::object, false)) {
    meta.generated = GeneratedPackage{read.string(*generated, "find"),
                                      read.string(*generated, "from"),
                                      read.strings(*generated, "files")};
  }
  if (!read.problem.empty()) {
    return fail("invalid entry metadata: " + read.problem);
  }
  return meta;
}

// ---------------------------------------------------------------------------- entries

Result<std::optional<EntryMeta>> read_entry(const Layout& layout, std::string_view name,
                                            std::string_view key, std::string_view source) {
  const fs::path path = meta_path(layout, name, key);
  if (!present(path)) {
    return std::nullopt;
  }
  // A store entry is used as it is: one that this user's builds did not make is not used.
  for (const fs::path& own : {layout.entry_dir(name, key), path}) {
    if (const std::string why = not_own(own); !why.empty()) {
      return fail(own.string() + " " + why + ", so it was not made by mud for this user",
                  "delete " + layout.entry_dir(name, key).string() + " to build it again");
    }
  }
  auto text = read_file(path);
  if (!text) {
    return std::unexpected(text.error());
  }
  auto meta = parse_meta(*text);
  if (!meta) {
    return fail(meta.error().message + " in " + path.string(),
                "delete " + layout.entry_dir(name, key).string() + " to build it again");
  }
  if (meta->name != name || meta->key != key) {
    return fail("the entry " + layout.entry_dir(name, key).string() + " holds " + meta->name +
                    " with key " + meta->key + ", not key " + std::string(key),
                "delete that folder to build it again");
  }
  if (!source.empty() && meta->source != source) {
    return fail("the entry " + layout.entry_dir(name, key).string() + " was built from " +
                    meta->source + ", not " + std::string(source),
                "delete that folder to build it again");
  }
  return std::optional<EntryMeta>(std::move(*meta));
}

Result<FileLock> lock_entry(const Layout& layout, std::string_view name, std::string_view key,
                            const std::function<void()>& on_wait) {
  return lock_file(layout.locks() / (folder_name(name, key) + ".lock"), on_wait);
}

Result<void> reset_entry(const Layout& layout, std::string_view name, std::string_view key) {
  // With the lock held, a staging folder for this key under any process id is left over.
  const std::string prefix = folder_name(name, key) + std::string(stage_marker);
  std::error_code error;
  for (fs::directory_iterator it(layout.store(), error), end; !error && it != end;
       it.increment(error)) {
    const std::string file = it->path().filename().string();
    if (file.starts_with(prefix) && stage_pid(file)) {
      if (auto removed = remove_folder(it->path()); !removed) {
        return removed;
      }
    }
  }
  if (!present(meta_path(layout, name, key))) {
    if (auto removed = remove_folder(layout.entry_dir(name, key)); !removed) {
      return removed;
    }
  }
  for (const fs::path& path : {layout.build_dir(name, key), layout.hook_dir(name, key),
                               layout.log_file(name, key)}) {
    if (auto removed = remove_folder(path); !removed) {
      return removed;
    }
  }
  return {};
}

fs::path stage_dir(const Layout& layout, std::string_view name, std::string_view key) {
  return layout.store() /
         (folder_name(name, key) + std::string(stage_marker) + std::to_string(process_id()));
}

Result<void> adopt_stage(const Layout& layout, std::string_view name, std::string_view key) {
  const fs::path stage = normalize_absolute(stage_dir(layout, name, key));
  const fs::path entry = normalize_absolute(layout.entry_dir(name, key));
  // DESTDIR is put in front of the absolute install path, root name and all left out.
  const fs::path installed = normalize_absolute(stage / entry.relative_path());

  const auto failed = [&](std::string message, std::string help = {}) -> Result<void> {
    (void)remove_folder(stage);
    return fail(std::move(message), std::move(help));
  };

  const std::vector<fs::path> files = files_under(stage);
  for (const fs::path& file : files) {
    const fs::path clean_file = normalize_absolute(file);
    const fs::path inside = clean_file.lexically_relative(installed);
    if (inside.empty() || *inside.begin() == "..") {
      const fs::path on_machine = fs::path("/") / clean_file.lexically_relative(stage);
      return failed("`" + std::string(name) + "` installs " + on_machine.generic_string() +
                        ", outside its prefix " + entry.string(),
                    "an install rule of the library uses an absolute destination");
    }
  }
  std::error_code status_error;
  if (files.empty() || !fs::is_directory(fs::symlink_status(installed, status_error))) {
    return failed("`" + std::string(name) + "` installs nothing",
                  "the library has no install rules, or they are behind an option");
  }

  if (present(entry)) {
    if (present(entry / meta_file_name)) {
      return failed("the entry " + entry.string() + " already exists");
    }
    if (auto removed = remove_folder(entry); !removed) {
      return failed(removed.error().message);
    }
  }
  std::error_code error;
  rename_path(installed, entry, error);
  if (error) {
    return failed("cannot move " + installed.string() + " to " + entry.string() + ": " +
                  os_message(error));
  }
  return remove_folder(stage);
}

Result<void> check_install(const Layout& layout, std::string_view name, std::string_view key,
                           const fs::path& manifest) {
  const fs::path entry = normalize_absolute(layout.entry_dir(name, key));
  const auto failed = [&](std::string message, std::string help) -> Result<void> {
    (void)discard_entry(layout, name, key);
    return fail(std::move(message), std::move(help));
  };

  // One installed file per line; a missing manifest lists nothing. CMake writes the paths
  // from the prefix it was given, but Windows paths compare without regard to case.
  const auto folded = [](const fs::path& path) {
    std::string text = path.generic_string();
#ifdef _WIN32
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) {
      return static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    });
#endif
    return fs::path(text);
  };
  const fs::path inside_root = folded(entry);
  std::string listed;
  if (present(manifest)) {
    auto text = read_file(manifest);
    if (!text) {
      return failed(text.error().message, text.error().help);
    }
    listed = std::move(*text);
  }
  std::size_t start = 0;
  while (start < listed.size()) {
    std::size_t end = listed.find('\n', start);
    if (end == std::string::npos) {
      end = listed.size();
    }
    std::string line = listed.substr(start, end - start);
    start = end + 1;
    if (!line.empty() && line.back() == '\r') {
      line.pop_back();
    }
    if (line.empty()) {
      continue;
    }
    const fs::path file = normalize_absolute(fs::path(line));
    const fs::path inside = folded(file).lexically_relative(inside_root);
    if (inside.empty() || *inside.begin() == "..") {
      return failed("`" + std::string(name) + "` installs " + file.generic_string() +
                        ", outside its prefix " + entry.string(),
                    "an install rule of the library uses an absolute destination; the file "
                    "was written there");
    }
  }
  if (files_under(entry).empty()) {
    return failed("`" + std::string(name) + "` installs nothing",
                  "the library has no install rules, or they are behind an option");
  }
  return {};
}

Result<void> commit_entry(const Layout& layout, const EntryMeta& meta) {
  const fs::path entry = layout.entry_dir(meta.name, meta.key);
  std::error_code error;
  if (!fs::is_directory(entry, error)) {
    return fail("cannot commit " + meta.name + ": " + entry.string() + " is not there");
  }
  const fs::path path = entry / meta_file_name;
  if (present(path)) {
    return fail("the entry " + entry.string() + " already exists");
  }
  return write_file(path, meta_json(meta));
}

Result<void> discard_entry(const Layout& layout, std::string_view name, std::string_view key) {
  if (present(meta_path(layout, name, key))) {
    return {}; // a complete entry is never removed
  }
  return remove_folder(layout.entry_dir(name, key));
}

void sweep_stale(const Layout& layout) {
  // Entries are staged under store/, sources under src/; both name the process in the folder.
  for (const fs::path& parent : {layout.store(), layout.src()}) {
    std::error_code error;
    std::vector<fs::path> stale;
    for (fs::directory_iterator it(parent, error), end; !error && it != end;
         it.increment(error)) {
      const std::optional<long> pid = stage_pid(it->path().filename().string());
      if (pid && *pid != process_id() && !process_running(*pid)) {
        stale.push_back(it->path());
      }
    }
    for (const fs::path& path : stale) {
      (void)remove_folder(path);
    }
  }
}

} // namespace mud
