// Compiler seeds: one CMake compiler detection reused by every fresh build folder that would
// repeat it. See docs/contracts/toolchain.md, "Compiler seeds".
#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "nlohmann/json.hpp"
#include "toolchain/internal.hpp"
#include "toolchain/toolchain.hpp"
#include "util/embedded.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// Bumped whenever what a seed holds, or how it is made, changes.
constexpr int seed_format = 1;

// Keeps the compiler detection CMake finds in CMakeFiles/<version>/ of a build folder without a
// cache, which it would otherwise delete.
constexpr std::string_view seed_argument = "-DCMAKE_PLATFORM_INFO_INITIALIZED:INTERNAL=1";

// The languages a seed holds. Any other language a project enables is detected as usual.
const std::vector<std::string> seed_languages = {"C", "CXX"};

constexpr std::string_view guard_name = "mud-seed.cmake";
constexpr std::string_view refused_name = "mud-seed-refused.txt";
constexpr std::string_view snapshot_name = "mud-seed-snapshot.txt";
constexpr std::string_view loaded_name = "mud-seed-loaded.txt";
constexpr std::string_view seed_file = "seed.json";

std::string_view guard_template() {
  return embedded_file("src/toolchain/mud-seed.cmake").value_or("");
}

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return getpid();
#endif
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size())) {
    text.replace(at, from.size(), to);
  }
  return text;
}

nlohmann::json file_identity(const fs::path& path) {
  std::error_code error;
  fs::path resolved = fs::canonical(path, error);
  if (error) {
    resolved = path;
  }
  std::error_code size_error;
  const std::uintmax_t size = fs::file_size(resolved, size_error);
  std::error_code time_error;
  const auto time = fs::last_write_time(resolved, time_error);
  return {{"path", resolved.generic_string()},
          {"size", size_error ? 0 : size},
          {"mtime", time_error ? 0 : static_cast<std::int64_t>(time.time_since_epoch().count())}};
}

std::string compiler_file_name(std::string_view language) {
  return "CMake" + std::string(language) + "Compiler.cmake";
}

// The first line of every seeded compiler file.
std::string guard_include() {
  return "include(\"${CMAKE_CURRENT_LIST_DIR}/" + std::string(guard_name) + "\" OPTIONAL)\n";
}

// The check, comparing with `variables`, or recording them when there are none.
std::string guard_text(std::string_view variables) {
  std::string languages;
  for (const std::string& language : seed_languages) {
    languages += (languages.empty() ? "" : " ") + language;
  }
  std::string text = replaced(std::string(guard_template()), "@MUD_SEED_LANGUAGES@", languages);
  std::string argument = "\"\"";
  if (!variables.empty()) {
    // A bracket argument whose closing bracket the text does not hold.
    std::string equals = "=";
    while (variables.find("]" + equals + "]") != std::string_view::npos) {
      equals += "=";
    }
    argument = "[" + equals + "[" + std::string(variables) + "]" + equals + "]";
  }
  return replaced(std::move(text), "@MUD_SEED_VARIABLES@", argument);
}

// The folder CMake keeps its detection in: CMakeFiles/<CMake's version>.
std::optional<fs::path> platform_dir(const fs::path& build_dir) {
  std::error_code error;
  for (fs::directory_iterator it(build_dir / "CMakeFiles", error), end; !error && it != end;
       it.increment(error)) {
    if (fs::exists(it->path() / "CMakeSystem.cmake", error)) {
      return it->path();
    }
  }
  return std::nullopt;
}

bool has_detected(const fs::path& platform) {
  std::error_code error;
  for (const std::string& language : seed_languages) {
    if (fs::exists(platform / ("CompilerId" + language), error)) {
      return true;
    }
  }
  return false;
}

// CMakeCache.txt with the build folder's path replaced, so two folders' caches can be compared.
std::string normalized_cache(const fs::path& build_dir) {
  std::string text = read_file(build_dir / "CMakeCache.txt").value_or("");
  for (const std::string& path : {build_dir.string(), build_dir.generic_string()}) {
    text = replaced(std::move(text), path, "<build>");
  }
  return text;
}

struct Seed {
  std::string version;                // CMake's, the folder name under CMakeFiles
  std::map<std::string, std::string> files; // file name -> text
};

// Makes the seed for `key` in `dir`: detects the compilers in an empty project, configures it
// again seeded to learn what the check must compare and what cache entries detection made, and
// a third time with the finished seed, which must give the cache the first configure gave.
// A seed that fails any of this is recorded as refused, so it is not tried again.
void make_seed(const Command& configure, const Tools& tools, const fs::path& toolchain_file,
               const std::string& key, const fs::path& dir) {
  const fs::path work = dir.parent_path() / (dir.filename().string() + ".tmp-" +
                                             std::to_string(process_id()));
  std::error_code error;
  fs::remove_all(work, error);
  std::string output; // what the last configure printed, for a refusal
  const auto finish = [&](nlohmann::json record, const std::map<std::string, std::string>& files) {
    record["key"] = key;
    const fs::path out = work / "seed";
    for (const auto& [name, text] : files) {
      if (!write_file(out / name, text)) {
        return;
      }
    }
    if (!write_file(out / seed_file, record.dump(2) + "\n")) {
      return;
    }
    std::error_code ignored;
    rename_path(out, dir, ignored);
  };
  const auto refuse = [&](const std::string& reason) {
    detail("compiler seed " + dir.filename().string() + " refused: " + reason);
    finish({{"refused", reason}, {"output", output}}, {});
  };
  const auto run_detect = [&](const fs::path& build, bool seeded) -> std::optional<int> {
    Command command;
    command.program = configure.program;
    command.base_env = configure.base_env;
    command.env = configure.env;
    command.args = {"-S", (work / "src").string(), "-B", build.string(), "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + tools.ninja.string(),
                    "-DCMAKE_TOOLCHAIN_FILE=" + toolchain_file.string(), "--no-warn-unused-cli"};
    if (seeded) {
      command.args.emplace_back(seed_argument);
    }
    auto ran = capture(command);
    if (!ran) {
      return std::nullopt;
    }
    output = ran->out + ran->err;
    return ran->exit_code;
  };

  std::string project = "cmake_minimum_required(VERSION 3.28)\nproject(mud_detect LANGUAGES";
  for (const std::string& language : seed_languages) {
    project += " " + language;
  }
  // A try_compile() reads the seeded files too: one must work with them.
  project += ")\ntry_compile(mud_detect_works SOURCE_FROM_CONTENT works.c \"int main(void) { "
             "return 0; }\" NO_CACHE)\nif(NOT mud_detect_works)\n  message(FATAL_ERROR "
             "\"try_compile() failed\")\nendif()";
  if (!write_file(work / "src" / "CMakeLists.txt", project + "\n")) {
    fs::remove_all(work, error);
    return;
  }

  // 1. Detection.
  const fs::path detected_dir = work / "detected";
  const std::optional<int> detected = run_detect(detected_dir, false);
  if (!detected) {
    fs::remove_all(work, error);
    return;
  }
  const std::optional<fs::path> platform = platform_dir(detected_dir);
  if (*detected != 0 || !platform) {
    refuse("CMake could not detect the compilers");
    fs::remove_all(work, error);
    return;
  }
  Seed seed;
  seed.version = platform->filename().string();
  std::map<std::string, std::string> originals;
  for (const std::string& language : seed_languages) {
    auto text = read_file(*platform / compiler_file_name(language));
    if (!text) {
      refuse("CMake wrote no " + compiler_file_name(language));
      fs::remove_all(work, error);
      return;
    }
    // A file that names the folder it was made in would carry that folder into every build.
    for (const std::string& path : {work.string(), work.generic_string()}) {
      if (text->find(path) != std::string::npos) {
        refuse(compiler_file_name(language) + " names the folder it was made in");
        fs::remove_all(work, error);
        return;
      }
    }
    originals[language] = std::move(*text);
  }

  // 2. Seeded, to record the variables the check compares and the cache without detection.
  const fs::path recorded_dir = work / "recorded";
  const fs::path recorded_platform = recorded_dir / "CMakeFiles" / seed.version;
  for (const auto& [language, text] : originals) {
    if (!write_file(recorded_platform / compiler_file_name(language), guard_include() + text)) {
      fs::remove_all(work, error);
      return;
    }
  }
  if (!write_file(recorded_platform / guard_name, guard_text(""))) {
    fs::remove_all(work, error);
    return;
  }
  const std::optional<int> recorded = run_detect(recorded_dir, true);
  if (!recorded) {
    fs::remove_all(work, error);
    return;
  }
  auto snapshot = read_file(recorded_platform / snapshot_name);
  if (*recorded != 0 || !snapshot || has_detected(recorded_platform)) {
    refuse("CMake did not accept the seed");
    fs::remove_all(work, error);
    return;
  }

  // 3. The finished seed, which must give the cache detection gave.
  const std::vector<internal::CacheEntry> detected_cache =
      internal::parse_cmake_cache(read_file(detected_dir / "CMakeCache.txt").value_or(""));
  const std::vector<internal::CacheEntry> recorded_cache =
      internal::parse_cmake_cache(read_file(recorded_dir / "CMakeCache.txt").value_or(""));
  for (const auto& [language, text] : originals) {
    std::string code =
        internal::seed_cache_code(detected_cache, recorded_cache, language, seed_languages);
    if (!code.empty()) {
      // Not in a try_compile() project, whose cache detection never touched.
      code = "get_property(_mud_seed_in_try_compile GLOBAL PROPERTY IN_TRY_COMPILE)\n"
             "if(NOT _mud_seed_in_try_compile)\n" +
             code + "endif()\nunset(_mud_seed_in_try_compile)\n";
    }
    seed.files[compiler_file_name(language)] = guard_include() + code + text;
  }
  if (snapshot->empty()) {
    refuse("CMake recorded no variables");
    fs::remove_all(work, error);
    return;
  }
  seed.files[std::string(guard_name)] = guard_text(*snapshot);
  const fs::path checked_dir = work / "checked";
  for (const auto& [name, text] : seed.files) {
    if (!write_file(checked_dir / "CMakeFiles" / seed.version / name, text)) {
      fs::remove_all(work, error);
      return;
    }
  }
  const std::optional<int> checked = run_detect(checked_dir, true);
  if (!checked) {
    fs::remove_all(work, error);
    return;
  }
  if (*checked != 0 || has_detected(checked_dir / "CMakeFiles" / seed.version)) {
    refuse("CMake did not accept the finished seed");
  } else if (normalized_cache(checked_dir) != normalized_cache(detected_dir)) {
    refuse("the seeded cache differs from the detected one");
  } else {
    nlohmann::json languages = nlohmann::json::array();
    for (const std::string& language : seed_languages) {
      languages.push_back(language);
    }
    finish({{"version", seed.version}, {"languages", languages}}, seed.files);
  }
  fs::remove_all(work, error);
}

// The seed for `key`, making it under its lock when there is none and `making` says so.
std::optional<Seed> find_seed(const Command& configure, const Tools& tools,
                              const fs::path& toolchain_file, const fs::path& home,
                              const std::string& key, SeedMaking making) {
  const std::string key16 = key.substr(0, 16);
  const fs::path dir = home / "seeds" / key16;
  std::error_code error;
  if (making == SeedMaking::make && !fs::exists(dir / seed_file, error)) {
    auto lock = lock_file(home / "locks" / ("seed-" + key16 + ".lock"));
    if (!lock) {
      return std::nullopt;
    }
    if (!fs::exists(dir / seed_file, error)) {
      // What a process that was stopped while making this seed left.
      std::vector<fs::path> stale;
      for (fs::directory_iterator it(dir.parent_path(), error), end; !error && it != end;
           it.increment(error)) {
        if (it->path().filename().string().starts_with(key16 + ".tmp-")) {
          stale.push_back(it->path());
        }
      }
      for (const fs::path& path : stale) {
        fs::remove_all(path, error);
      }
      make_seed(configure, tools, toolchain_file, key, dir);
    }
  }
  auto text = read_file(dir / seed_file);
  if (!text) {
    return std::nullopt;
  }
  const nlohmann::json record = nlohmann::json::parse(*text, nullptr, false);
  if (!record.is_object() || record.value("key", "") != key || record.contains("refused") ||
      !record.contains("version") || !record["version"].is_string()) {
    return std::nullopt;
  }
  Seed seed;
  seed.version = record["version"].get<std::string>();
  if (seed.version.empty() || seed.version.find_first_of("/\\") != std::string::npos ||
      seed.version.starts_with(".")) {
    return std::nullopt;
  }
  std::vector<std::string> names = {std::string(guard_name)};
  for (const std::string& language : seed_languages) {
    names.push_back(compiler_file_name(language));
  }
  for (const std::string& name : names) {
    auto file = read_file(dir / name);
    if (!file || !file->starts_with(name == guard_name ? "#" : guard_include())) {
      return std::nullopt;
    }
    seed.files[name] = std::move(*file);
  }
  return seed;
}

} // namespace

std::string internal::seed_key_json(const Tools& tools, const Compiler& compiler,
                                    std::string_view toolchain,
                                    const std::map<std::string, std::string>& environment) {
  nlohmann::json env = nlohmann::json::object();
  for (const auto& [name, value] : environment) {
    // Differs between the configures of one profile and is not read by detection.
    if (name != "PKG_CONFIG_LIBDIR" && name != "PKG_CONFIG_PATH") {
      env[name] = value;
    }
  }
  const nlohmann::json json = {
      {"seed", seed_format},
      {"guard", sha256_hex(guard_template())},
      {"os", to_string(host_os())},
      {"arch", to_string(host_arch())},
      {"cmake", {{"executable", file_identity(tools.cmake)}, {"version", tools.cmake_version}}},
      {"generator", "Ninja"},
      {"ninja", file_identity(tools.ninja)},
      {"toolchain", toolchain},
      {"compiler",
       {{"cc", file_identity(compiler.cc)},
        {"cxx", file_identity(compiler.cxx)},
        {"id", compiler.id},
        {"version", compiler.version},
        {"frontend", compiler.frontend},
        {"stdlib", compiler.stdlib},
        {"c_id", compiler.c_id},
        {"c_version", compiler.c_version},
        {"c_frontend", compiler.c_frontend},
        {"sysroot", compiler.sysroot.generic_string()},
        {"sdk_version", compiler.sdk_version}}},
      {"environment", env},
  };
  return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::vector<internal::CacheEntry> internal::parse_cmake_cache(std::string_view text) {
  std::vector<CacheEntry> entries;
  std::string help;
  while (!text.empty()) {
    const std::size_t newline = text.find('\n');
    std::string_view line = text.substr(0, newline);
    text = newline == std::string_view::npos ? std::string_view() : text.substr(newline + 1);
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (line.starts_with("//")) {
      // CMake splits a long help text into lines of its own and writes a newline as "\n".
      std::string_view part = line.substr(2);
      if (part.starts_with("\\n")) {
        help += '\n';
        part.remove_prefix(2);
      }
      help += part;
      continue;
    }
    if (line.empty() || line.starts_with('#')) {
      help.clear();
      continue;
    }
    CacheEntry entry;
    std::size_t name_end = 0;
    if (line.starts_with('"')) {
      name_end = line.find('"', 1);
      if (name_end == std::string_view::npos) {
        help.clear();
        continue;
      }
      entry.name = std::string(line.substr(1, name_end - 1));
      ++name_end;
    } else {
      name_end = line.find(':');
      if (name_end == std::string_view::npos) {
        help.clear();
        continue;
      }
      entry.name = std::string(line.substr(0, name_end));
    }
    const std::size_t equals = line.find('=', name_end);
    if (name_end >= line.size() || line[name_end] != ':' || equals == std::string_view::npos) {
      help.clear();
      continue;
    }
    entry.type = std::string(line.substr(name_end + 1, equals - name_end - 1));
    entry.value = std::string(line.substr(equals + 1));
    entry.help = std::move(help);
    help.clear();
    entries.push_back(std::move(entry));
  }
  return entries;
}

std::string internal::seed_cache_code(const std::vector<CacheEntry>& detected,
                                      const std::vector<CacheEntry>& seeded,
                                      std::string_view language,
                                      const std::vector<std::string>& languages) {
  std::set<std::string> present;
  for (const CacheEntry& entry : seeded) {
    present.insert(entry.name);
  }
  std::set<std::string> made;
  for (const CacheEntry& entry : detected) {
    if (!present.contains(entry.name)) {
      made.insert(entry.name);
    }
  }
  const auto belongs = [&](const std::string& name) {
    for (const std::string& other : languages) {
      if (name.starts_with("CMAKE_" + other + "_")) {
        return other == language;
      }
    }
    return true;
  };
  std::string code;
  for (const CacheEntry& entry : detected) {
    if (!made.contains(entry.name) || entry.name.ends_with("-ADVANCED") || !belongs(entry.name)) {
      continue;
    }
    code += "set(" + entry.name + " " + cmake_quoted(entry.value) + " CACHE " + entry.type + " " +
            cmake_quoted(entry.help) + ")\n";
    if (made.contains(entry.name + "-ADVANCED")) {
      code += "set_property(CACHE " + entry.name + " PROPERTY ADVANCED 1)\n";
    }
  }
  return code;
}

bool seed_configure(Command& configure, const fs::path& build_dir, const fs::path& home,
                    const Tools& tools, const Compiler& compiler, const fs::path& toolchain_file,
                    SeedMaking making) {
  if (!get_env("MUD_NO_SEED").value_or("").empty() || !configure.base_env ||
      guard_template().empty()) {
    return false;
  }
  std::error_code error;
  if (fs::exists(build_dir / "CMakeCache.txt", error) || error) {
    return false;
  }
  auto toolchain = read_file(toolchain_file);
  if (home.empty() || !toolchain) {
    return false;
  }
  std::map<std::string, std::string> environment = *configure.base_env;
  for (const auto& [name, value] : configure.env) {
    environment[name] = value;
  }
  const std::string key =
      sha256_hex(internal::seed_key_json(tools, compiler, *toolchain, environment));
  const std::optional<Seed> seed = find_seed(configure, tools, toolchain_file, home, key, making);
  if (!seed) {
    return false;
  }
  const fs::path platform = build_dir / "CMakeFiles" / seed->version;
  fs::remove_all(platform, error);
  fs::remove(build_dir / "CMakeFiles" / refused_name, error);
  for (const auto& [name, text] : seed->files) {
    if (!write_file(platform / name, text)) {
      fs::remove_all(platform, error);
      return false;
    }
  }
  configure.args.emplace_back(seed_argument);
  return true;
}

bool seed_refused(Command& configure, const fs::path& build_dir) {
  std::erase(configure.args, std::string(seed_argument));
  std::error_code error;
  const bool refused = fs::exists(build_dir / "CMakeFiles" / refused_name, error);
  std::vector<fs::path> seeded;
  for (fs::directory_iterator it(build_dir / "CMakeFiles", error), end; !error && it != end;
       it.increment(error)) {
    std::error_code ignored;
    if (fs::exists(it->path() / guard_name, ignored)) {
      seeded.push_back(it->path());
    }
  }
  for (const fs::path& platform : seeded) {
    std::error_code ignored;
    const std::string loaded = read_file(platform / loaded_name).value_or("");
    if (refused || loaded.empty()) {
      // Stopped by the check, or before any language: a later configure detects afresh.
      fs::remove_all(platform, ignored);
      continue;
    }
    // The seeded files of languages this configure did not enable: a later configure that
    // enables one detects it. The check and its list stay, since CMake read the check: Ninja
    // would configure again were it gone. In later configures it compares nothing.
    for (const std::string& language : seed_languages) {
      const std::string name = compiler_file_name(language);
      if (loaded.find(name + "\n") == std::string::npos) {
        fs::remove(platform / name, ignored);
      }
    }
  }
  if (refused) {
    // The rest of what the configure wrote before the check stopped it.
    fs::remove(build_dir / "CMakeFiles" / refused_name, error);
    fs::remove(build_dir / "CMakeCache.txt", error);
  }
  return refused;
}

} // namespace mud
