// Adoption of a CMake project that does not use mud yet: the project's own toolchain file, mud
// init's observing configure and what `mud status` reads of the last configure.
// Rules: docs/adopting.md, docs/contracts/cli.md (`init`, `status`) and interception.md ("Left
// to the machine").
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "deps/backends.hpp"
#include "deps/deps.hpp"
#include "deps/plan.hpp"
#include "driver/driver.hpp"
#include "driver/uses.hpp"
#include "driver/wrapped.hpp"
#include "gen/gen.hpp"
#include "index/index.hpp"
#include "intercept/intercept.hpp"
#include "manifest/manifest.hpp"
#include "nlohmann/json.hpp"
#include "util/build_output.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// A toolchain file as `[cmake] toolchain` names it: relative to the project when inside it.
// Nothing for a value with CMake preset macros other than ${sourceDir} and $env/$penv.
std::optional<std::string> toolchain_entry(const fs::path& project_root, std::string value) {
  for (const std::string_view macro : {"${sourceDir}/", "${sourceDir}\\"}) {
    if (value.starts_with(macro)) value.erase(0, macro.size());
  }
  if (value.starts_with("$penv{")) value.replace(0, 6, "$env{");
  std::replace(value.begin(), value.end(), '\\', '/');
  if (value.empty() || value.find("${") != std::string::npos ||
      value.find('$', value.starts_with("$env{") ? 1 : 0) != std::string::npos) {
    return std::nullopt;
  }
  const fs::path path(value);
  if (path.is_absolute()) {
    std::error_code error;
    const fs::path relative = fs::relative(path, project_root, error);
    if (!error && !relative.empty() && !relative.generic_string().starts_with("..")) {
      value = relative.generic_string();
    }
  }
  if (!resolve_toolchain(project_root, value)) return std::nullopt;
  return value;
}

// The toolchain file named by a configure preset of CMakePresets.json, the first that names one.
std::optional<std::string> preset_toolchain(const fs::path& project_root) {
  const auto text = read_file(project_root / "CMakePresets.json");
  if (!text) return std::nullopt;
  const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) return std::nullopt;
  const auto presets = json.find("configurePresets");
  if (presets == json.end() || !presets->is_array()) return std::nullopt;
  for (const nlohmann::json& preset : *presets) {
    if (!preset.is_object()) continue;
    std::string value;
    if (const auto file = preset.find("toolchainFile");
        file != preset.end() && file->is_string()) {
      value = file->get<std::string>();
    } else if (const auto cache = preset.find("cacheVariables");
               cache != preset.end() && cache->is_object()) {
      const auto entry = cache->find("CMAKE_TOOLCHAIN_FILE");
      if (entry != cache->end() && entry->is_string()) {
        value = entry->get<std::string>();
      } else if (entry != cache->end() && entry->is_object() && entry->contains("value") &&
                 (*entry)["value"].is_string()) {
        value = (*entry)["value"].get<std::string>();
      }
    }
    // A package manager's only: a preset may also name a toolchain to compile for another machine.
    if (!value.ends_with("vcpkg.cmake") && !value.ends_with("conan_toolchain.cmake")) continue;
    if (auto entry = toolchain_entry(project_root, value)) return entry;
  }
  return std::nullopt;
}

std::string tail(std::string_view text, std::size_t lines) {
  std::size_t at = text.size();
  if (at > 0 && text[at - 1] == '\n') --at;
  for (std::size_t seen = 0; at > 0; --at) {
    if (text[at - 1] == '\n' && ++seen == lines) break;
  }
  return std::string(text.substr(at));
}

std::vector<std::string> split(std::string_view text, char separator) {
  std::vector<std::string> parts;
  for (std::size_t at = 0; at <= text.size();) {
    const std::size_t next = std::min(text.find(separator, at), text.size());
    if (next > at) parts.emplace_back(text.substr(at, next - at));
    at = next + 1;
  }
  return parts;
}

// The pkg-config modules a configure found, from its cache: FindPkgConfig keeps
// `<prefix>_MODULE_NAME` and `<prefix>_PREFIX` for each module it found, and the hook
// `<prefix>=<module>=<package>` of those that a store entry's own package asked for.
std::vector<FoundModule> found_modules(const fs::path& build_dir) {
  std::vector<FoundModule> found;
  const auto text = read_file(build_dir / "CMakeCache.txt");
  if (!text) return found;
  std::map<std::string, std::string> names;    // cache prefix -> module
  std::map<std::string, std::string> prefixes; // cache prefix -> its prefix variable
  std::map<std::string, std::string> asked;    // "<cache prefix>=<module>" -> the store's package
  std::string_view rest = *text;
  while (!rest.empty()) {
    const std::size_t end = rest.find('\n');
    std::string_view line = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view() : rest.substr(end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    const std::size_t colon = line.find(":INTERNAL=");
    if (colon == std::string_view::npos) continue;
    const std::string_view key = line.substr(0, colon);
    const std::string value(line.substr(colon + 10));
    if (key == "MUD_LIBRARY_MODULES") {
      for (const std::string& item : split(value, ';')) {
        if (const std::size_t at = item.rfind('='); at != std::string::npos) {
          asked[item.substr(0, at)] = item.substr(at + 1);
        }
      }
      continue;
    }
    for (const auto& [suffix, into] : {std::pair{std::string_view("_MODULE_NAME"), &names},
                                       std::pair{std::string_view("_PREFIX"), &prefixes}}) {
      if (key.ends_with(suffix) && key.size() > suffix.size()) {
        (*into)[std::string(key.substr(0, key.size() - suffix.size()))] = value;
      }
    }
  }
  for (const auto& [key, name] : names) {
    if (name.empty() || key.starts_with("MUD_MODULE_")) continue; // mud-machine.cmake's own
    const auto prefix = prefixes.find(key);
    const auto library = asked.find(key + "=" + name);
    FoundModule module{name, prefix == prefixes.end() ? "" : prefix->second,
                       library == asked.end() ? "" : library->second};
    const auto same = std::ranges::find(found, name, &FoundModule::name);
    if (same == found.end()) {
      found.push_back(std::move(module));
      continue;
    }
    if (same->prefix.empty()) same->prefix = module.prefix;
    if (module.library.empty()) same->library.clear(); // the project asks for it too
  }
  std::ranges::sort(found, {}, &FoundModule::name);
  return found;
}

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// A pkg-config module of a `<module> [<op> <version>]` spec.
std::string module_of(std::string_view spec) {
  const std::size_t op = spec.find_first_of("<>=! ");
  return std::string(spec.substr(0, op));
}

void add_missing(std::vector<MissingLookup>& missing, MissingLookup lookup) {
  const auto same = std::ranges::find_if(missing, [&](const MissingLookup& m) {
    return m.kind == lookup.kind && m.name == lookup.name;
  });
  if (same == missing.end()) {
    missing.push_back(std::move(lookup));
  } else if (lookup.required) {
    same->required = true;
  }
}

// The pkg-config modules FindPkgConfig and cmake_pkg_config() reported not found in CMake's
// output. A QUIET pkg_check_modules prints nothing, and is not seen. pkg_search_module does not
// print which of its modules it found: `cached`, those CMake's cache has, tells.
void pkg_config_misses(std::vector<MissingLookup>& missing, std::string_view output,
                       const std::vector<FoundModule>& cached) {
  const std::vector<std::string_view> lines = lines_of(output);
  for (std::size_t i = 0; i < lines.size(); ++i) {
    std::string_view line = lines[i];
    for (const std::string_view head :
         {"-- Checking for module '", "-- Checking for modules '",
          "-- Checking for one of the modules '"}) {
      if (!line.starts_with(head) || !line.ends_with('\'')) continue;
      const bool one_of = head.find("one of") != std::string_view::npos;
      const std::string_view listed = line.substr(head.size(), line.size() - head.size() - 1);
      std::vector<std::string> modules;
      for (const std::string& spec : split(listed, ';')) modules.push_back(module_of(spec));
      std::set<std::string> found;
      for (std::size_t j = i + 1; j < lines.size() && lines[j].starts_with("--   "); ++j) {
        if (lines[j].starts_with("--   Found ")) {
          std::string_view rest = lines[j].substr(11);
          found.insert(std::string(rest.substr(0, rest.find(','))));
        }
      }
      if (one_of) {
        for (const FoundModule& module : cached) found.insert(module.name);
        if (std::ranges::any_of(modules, [&](const std::string& m) { return found.contains(m); })) {
          break;
        }
      }
      for (const std::string& module : modules) {
        if (!found.contains(module) && !module.empty()) {
          add_missing(missing, {MissingLookup::Kind::pkg_config, module, {module}, false, {}, false});
        }
      }
      break;
    }
    if (line == "The following required packages were not found:" ||
        line.ends_with("The following required packages were not found:")) {
      for (std::size_t j = i + 1; j < lines.size(); ++j) {
        std::string_view item = lines[j];
        while (item.starts_with(' ')) item.remove_prefix(1);
        if (!item.starts_with("- ")) break;
        const std::string module = module_of(item.substr(2));
        add_missing(missing, {MissingLookup::Kind::pkg_config, module, {module}, true, {}, false});
      }
    }
    const std::string_view cmake_pkg = "cmake_pkg_config Could not find pkg-config: '";
    if (const std::size_t at = line.find(cmake_pkg); at != std::string_view::npos) {
      std::string_view rest = line.substr(at + cmake_pkg.size());
      const std::string module(rest.substr(0, rest.find('\'')));
      add_missing(missing, {MissingLookup::Kind::pkg_config, module, {module}, true, {}, false});
    }
  }
}

// The headers of the project's own check_include_file and kin that did not compile, from
// CMake's configure log.
void include_misses(std::vector<MissingLookup>& missing, const fs::path& build_dir) {
  const auto text = read_file(build_dir / "CMakeFiles" / "CMakeConfigureLog.yaml");
  if (!text) return;
  bool include_check = false;
  bool own = false;
  std::vector<std::string> headers;
  int exit_code = 0;
  const auto finish = [&] {
    if (include_check && own && exit_code != 0) {
      for (const std::string& header : headers) {
        add_missing(missing, {MissingLookup::Kind::include_file, header, {header}, false, {}, false});
      }
    }
    include_check = own = false;
    headers.clear();
    exit_code = 0;
  };
  bool after_include_frame = false;
  for (std::string_view line : lines_of(*text)) {
    if (line == "  -") {
      finish();
      after_include_frame = false;
      continue;
    }
    if (line.starts_with("      - \"") && line.ends_with('"')) {
      const std::string_view item = line.substr(9, line.size() - 10);
      if (item.find("CheckIncludeFile") != std::string_view::npos) {
        include_check = true;
        after_include_frame = true;
        continue;
      }
      if (after_include_frame) {
        // The frame that called check_include_file: the project's, unless CMake's own modules.
        own = item.find("/Modules/") == std::string_view::npos;
        after_include_frame = false;
        continue;
      }
      for (const std::string_view prefix :
           {"Looking for include files ", "Looking for include file ", "Looking for "}) {
        if (include_check && item.starts_with(prefix)) {
          std::string list(item.substr(prefix.size()));
          for (char& c : list) {
            if (c == ',') c = ';';
          }
          for (std::string header : split(list, ';')) {
            while (header.starts_with(' ')) header.erase(0, 1);
            if (!header.empty()) headers.push_back(std::move(header));
          }
          break;
        }
      }
      continue;
    }
    if (line.starts_with("      exitCode: ")) {
      exit_code = std::atoi(std::string(line.substr(16)).c_str());
    }
  }
  finish();
}

// The variables of CMake's error about what is linked or included and was not found ("The following
// variables are used in this project, but they are set to NOTFOUND", then each at the start of a
// line). A Find module that the project asks for in another spelling than its own lets a REQUIRED
// lookup through: find_package(freetype), where CMake's module says Freetype_FOUND.
void notfound_variables(std::vector<MissingLookup>& missing, std::string_view output) {
  bool listed = false;
  for (const std::string_view line : lines_of(output)) {
    if (line.find("but they are set to NOTFOUND") != std::string_view::npos) {
      listed = true;
      continue;
    }
    if (!listed || line.starts_with(' ') || line.starts_with("Please set them")) continue;
    std::string_view variable = line.substr(0, line.find_first_of(" \r"));
    if (variable.empty()) {
      listed = false;
      continue;
    }
    const bool library = lowered(variable).find("_inc") == std::string::npos;
    const auto kind = library ? MissingLookup::Kind::library : MissingLookup::Kind::path;
    if (std::ranges::any_of(missing, [&](const MissingLookup& m) {
          return m.name == variable || lowered(m.name) == variable_base(variable);
        })) {
      continue;
    }
    missing.push_back({kind, std::string(variable), {variable_base(variable)}, true, {}, false});
  }
}

// Sets `package` of each lookup the index answers, and drops those neither the index nor a
// [cmake] line can, and those of a package the build has already.
void name_packages(std::vector<MissingLookup>& missing, const std::set<std::string>& dependencies,
                   std::string_view output, const PackageNamer& namer) {
  const std::optional<Index>& index = namer.index;
  const std::optional<NameMap>& map = namer.map;
  const std::size_t error_at = output.find("CMake Error");
  const std::string errors = lowered(error_at == std::string_view::npos ? std::string_view()
                                                                         : output.substr(error_at));
  std::erase_if(missing, [&](MissingLookup& lookup) {
    if (index && map && lookup.kind != MissingLookup::Kind::tool) {
      if (lookup.kind == MissingLookup::Kind::find_package) {
        if (auto package = map->package_for_find(lookup.name, lookup.looked_for)) {
          lookup.package = *package;
        } else if (index->find(lowered(lookup.name))) {
          lookup.package = lowered(lookup.name);
        }
      } else {
        const std::vector<std::string>& names =
            lookup.looked_for.empty() ? std::vector<std::string>{lookup.name} : lookup.looked_for;
        for (const std::string& name : names) {
          if (auto package = namer.package_for(name, lookup.kind)) {
            lookup.package = *package;
            break;
          }
        }
      }
    }
    for (const std::string& word : [&] {
           std::vector<std::string> words = lookup.looked_for;
           words.push_back(lookup.name);
           return words;
         }()) {
      // As a word of its own: `ssl` is not what an error about openssl names. A library's file
      // starts with "lib".
      if (const std::string name = lowered(word);
          name.size() >= 3 && (has_word(errors, name) || has_word(errors, "lib" + name))) {
        lookup.mentioned = true;
      }
    }
    if (!lookup.package.empty() && dependencies.contains(lookup.package)) return true;
    return lookup.package.empty() &&
           (!lookup.mentioned || lookup.kind == MissingLookup::Kind::include_file);
  });
}

// A value of the CMake cache of `build_dir`, or empty.
std::string cache_value(const fs::path& build_dir, std::string_view name) {
  const auto text = read_file(build_dir / "CMakeCache.txt");
  if (!text) return {};
  for (std::string_view line : lines_of(*text)) {
    if (line.starts_with(name) && line.size() > name.size() && line[name.size()] == ':') {
      const std::size_t equals = line.find('=');
      if (equals != std::string_view::npos) return std::string(line.substr(equals + 1));
    }
  }
  return {};
}

// Whether `file` is inside the folder `root`, both as CMake writes them ('/', absolute).
bool inside(std::string file, std::string root) {
  if (root.empty()) return false;
#ifdef _WIN32
  file = lowered(file);
  root = lowered(root);
#endif
  if (!root.ends_with('/')) root += '/';
  return file.starts_with(root);
}

} // namespace

std::vector<MissingLookup> project_lookups_not_found(const std::vector<Request>& requests,
                                                     const std::string& source_dir) {
  std::vector<MissingLookup> missing;
  for (std::size_t i = 0; i < requests.size(); ++i) {
    const Request& request = requests[i];
    const bool refused = request.answer == Request::Answer::not_found ||
                         ((request.answer == Request::Answer::machine ||
                           request.answer == Request::Answer::library ||
                           request.answer == Request::Answer::tool) &&
                          !request.found);
    if (request.kind != Request::Kind::find_package || !refused) continue;
    if (fs::path(request.from).filename() == names::deps_file) continue; // mud's own
    // A tool the machine lacks: one to install, never a package of the index.
    const auto kind = request.answer == Request::Answer::tool ? MissingLookup::Kind::tool
                                                              : MissingLookup::Kind::find_package;
    bool required = request.required;
    if (request.depth != 0) {
      // Nested: the project's own when a file of its source asked, as its own Find module
      // wrapping CMake's does (RPCS3's FindZLIB.cmake). Required when the lookup it is nested
      // in, of the same name, was.
      if (!inside(request.from, source_dir)) continue;
      for (std::size_t j = i; j-- > 0;) {
        if (requests[j].depth == request.depth - 1) {
          required = required || (requests[j].required && lowered(requests[j].name) ==
                                                               lowered(request.name));
          break;
        }
      }
    }
    add_missing(missing, {kind, request.name, request.names, required, {}, false});
  }
  return missing;
}

std::vector<MissingLookup> split_parts_not_found(const std::vector<Request>& requests,
                                                 const PackageNamer& namer) {
  std::vector<MissingLookup> missing;
  if (!namer.map) return missing;
  std::vector<const Request*> log;
  for (const Request& request : requests) {
    log.push_back(&request);
  }
  for (std::size_t i = 0; i < log.size(); ++i) {
    if (log[i]->answer != Request::Answer::store_rejected || log[i]->depth != 0) continue;
    for (const deps::MissingPart& part : deps::missing_parts(log, i, *namer.map)) {
      add_missing(missing, {MissingLookup::Kind::find_package, part.name, {}, log[i]->required,
                            part.package, false});
    }
  }
  return missing;
}

namespace {

// `requests` are the lookups of the last configure into `build_dir`.
std::vector<MissingLookup> missing_among(const fs::path& build_dir,
                                         const std::vector<Request>& requests,
                                         const std::set<std::string>& dependencies,
                                         const PackageNamer& namer) {
  const fs::path hook_dir = build_dir / names::project_hook_dir;
  std::vector<MissingLookup> missing;
  missing = project_lookups_not_found(
      requests, project_source(cache_value(build_dir, "CMAKE_HOME_DIRECTORY")).generic_string());
  for (MissingLookup& part : split_parts_not_found(requests, namer)) {
    add_missing(missing, std::move(part));
  }
  for (const MissingFind& find : read_missing_finds(hook_dir)) {
    MissingLookup lookup{MissingLookup::Kind::library, find.variable, find.names, false, {}, false};
    if (find.kind == "path") lookup.kind = MissingLookup::Kind::path;
    if (find.kind == "file") lookup.kind = MissingLookup::Kind::file;
    if (find.kind == "program") lookup.kind = MissingLookup::Kind::program;
    add_missing(missing, std::move(lookup));
  }
  const std::string output = read_file(configure_output_file(hook_dir)).value_or("");
  const bool open = read_found_packages(hook_dir).open;
  pkg_config_misses(missing, output, found_modules(build_dir));
  include_misses(missing, build_dir);
  notfound_variables(missing, output);
  name_packages(missing, dependencies, output, namer);
  for (MissingLookup& lookup : missing) lookup.open = open;
  return likely_first(std::move(missing));
}

} // namespace

std::vector<MissingLookup> missing_lookups(const fs::path& build_dir,
                                           const std::set<std::string>& dependencies) {
  return missing_among(build_dir, configured_requests(build_dir), dependencies, PackageNamer{});
}

std::vector<MissingLookup> likely_first(std::vector<MissingLookup> missing) {
  std::ranges::stable_sort(missing, {}, [](const MissingLookup& m) {
    return std::pair(m.mentioned ? 0 : m.required ? 1 : 2, m.package.empty());
  });
  return missing;
}

std::string missing_hint(const MissingLookup& missing) {
#if defined(__APPLE__)
  return missing_hint(missing, Os::macos, "");
#elif defined(_WIN32)
  return missing_hint(missing, Os::windows, "");
#else
  return missing_hint(missing, Os::linux_os, host_os_release());
#endif
}

std::string missing_hint(const MissingLookup& missing, Os os, std::string_view os_release) {
  if (!missing.package.empty()) return std::string(names::tool) + " add " + missing.package;
  // Nothing on the machine is refused in an open build: there is no line that would let it in.
  if (missing.open && missing.kind != MissingLookup::Kind::tool &&
      missing.kind != MissingLookup::Kind::program) {
    return "install it, as the project's instructions say";
  }
  const auto line = [&](std::string_view key) {
    return "if this machine has it, add `" + std::string(key) + " = [\"" + missing.name +
           "\"]` under [cmake]";
  };
  // A program: what installs it, where the build's search reaches (on Windows the user's PATH,
  // on Linux and macOS /usr/bin and /bin), and the line for a copy elsewhere.
  const auto install = [&](const std::string& program, std::string_view key) {
    const std::string from_machine =
        missing.open ? "" : "`" + std::string(key) + " = [\"" + missing.name + "\"]`";
    return deps::tool_install_help(program, os, os_release, from_machine);
  };
  switch (missing.kind) {
  case MissingLookup::Kind::tool:
    return install(tool_program(missing.name, os), "from-machine");
  case MissingLookup::Kind::program:
    return install(missing.looked_for.empty() ? missing.name : missing.looked_for.front(),
                   "variables-from-machine");
  case MissingLookup::Kind::find_package:
    return line("from-machine");
  case MissingLookup::Kind::pkg_config:
    return line("pkg-config-from-machine");
  case MissingLookup::Kind::include_file:
    return {};
  default:
    return line("variables-from-machine");
  }
}

std::string missing_help(const MissingLookup& missing) {
  const std::string hint = missing_hint(missing);
  // A program the search did not find is one the machine lacks, not one mud refused.
  const bool program = missing.package.empty() && (missing.kind == MissingLookup::Kind::program ||
                                                   missing.kind == MissingLookup::Kind::tool);
  return (missing.open ? "CMake does not find `" + missing.name + "` on this machine"
          : program ? "`" + missing.name + "` (" + missing_what(missing) + ") found nothing"
                  : "mud answered `" + missing.name + "` \"not found\"") +
         (hint.empty() ? "" : ": " + hint);
}

bool names_missing(std::string_view error, const MissingLookup& missing, Os os) {
  return error.find("`" + missing.name + "`") != std::string_view::npos ||
         (missing.kind == MissingLookup::Kind::tool &&
          error.find("needs `" + tool_program(missing.name, os) + "`") != std::string_view::npos);
}

std::string old_tool_help(std::string_view output, Os os) {
  if (os != Os::macos) return {};
  // Ninja prints "FAILED: ..." and then the command. The Xcode command line tools' bison is 2.3,
  // from 2006, and takes none of bison 3's options (thrift's --file-prefix-map).
  bool failed = false;
  for (const std::string_view line : lines_of(output)) {
    if (failed && line.find("/usr/bin/bison ") != std::string_view::npos) {
      return "the command that failed ran /usr/bin/bison, the Xcode command line tools' bison "
             "2.3; for a project that needs a newer one: brew install bison, put its folder first "
             "on PATH (export PATH=\"$(brew --prefix bison)/bin:$PATH\") and add "
             "`from-machine = [\"BISON\"]` under [cmake]";
    }
    failed = line.starts_with("FAILED: ");
  }
  return {};
}

std::string missing_what(const MissingLookup& missing) {
  std::string what;
  switch (missing.kind) {
  case MissingLookup::Kind::find_package:
  case MissingLookup::Kind::tool: what = "find_package"; break;
  case MissingLookup::Kind::pkg_config: what = "pkg-config"; break;
  case MissingLookup::Kind::include_file: what = "check_include_file"; break;
  case MissingLookup::Kind::library: what = "find_library"; break;
  case MissingLookup::Kind::path: what = "find_path"; break;
  case MissingLookup::Kind::file: what = "find_file"; break;
  case MissingLookup::Kind::program: what = "find_program"; break;
  }
  if (!missing.looked_for.empty() && missing.kind != MissingLookup::Kind::pkg_config &&
      missing.kind != MissingLookup::Kind::include_file) {
    what += " of " + missing.looked_for.front();
  }
  if (!missing.required) what += ", optional";
  return what;
}

std::string missing_text(const MissingLookup& missing) {
  const std::string hint = missing_hint(missing);
  return "`" + missing.name + "` (" + missing_what(missing) + ")" +
         (hint.empty() ? "" : ": " + hint);
}

namespace {

// "a/b.h" of a line that shows a compiler's source, "    1 | #include <a/b.h>", else empty.
std::string included_header(std::string_view line) {
  const std::size_t bar = line.find(" | ");
  if (bar == std::string_view::npos ||
      line.substr(0, bar).find_first_not_of(" 0123456789") != std::string_view::npos) {
    return {};
  }
  line.remove_prefix(bar + 3);
  const auto skip = [&](std::string_view word) {
    line.remove_prefix(std::min(line.find_first_not_of(" \t"), line.size()));
    const bool there = line.starts_with(word);
    line.remove_prefix(there ? word.size() : 0);
    return there;
  };
  if (!skip("#") || !skip("include") || !(skip("<") || skip("\""))) {
    return {};
  }
  return std::string(line.substr(0, line.find_first_of(">\"")));
}

} // namespace

std::vector<MissingFile> missing_files(std::string_view output) {
  std::vector<MissingFile> files;
  const auto add = [&](bool library, std::string_view name) {
    while (!name.empty() && (name.back() == ' ' || name.back() == '\'' || name.back() == '"')) {
      name.remove_suffix(1);
    }
    if (name.empty()) return;
    MissingFile file{library, std::string(name)};
    if (std::ranges::find_if(files, [&](const MissingFile& f) {
          return f.library == file.library && f.name == file.name;
        }) == files.end()) {
      files.push_back(std::move(file));
    }
  };
  // The text between `head` and `tail` in `line`, after the first `head`.
  const auto between = [](std::string_view line, std::string_view head,
                          std::string_view tail) -> std::optional<std::string_view> {
    const std::size_t at = line.find(head);
    if (at == std::string_view::npos) return std::nullopt;
    std::string_view rest = line.substr(at + head.size());
    const std::size_t end = tail.empty() ? rest.size() : rest.find(tail);
    if (end == std::string_view::npos) return std::nullopt;
    return rest.substr(0, end);
  };
  std::string before; // the line above
  for (const std::string_view line : lines_of(output)) {
    // GCC in another language than English: "fatal error: openssl/ssl.h: Datei oder Verzeichnis
    // nicht gefunden", above "    1 | #include <openssl/ssl.h>".
    const std::string plain = without_colour(line);
    if (const std::string header = included_header(plain);
        !header.empty() && (before.find(": " + header + ": ") != std::string::npos ||
                            before.find(" : " + header + " : ") != std::string::npos)) {
      add(false, header);
    }
    before = plain;
    // GCC: "fatal error: openssl/ssl.h: No such file or directory"; Clang: "fatal error:
    // 'openssl/ssl.h' file not found"; MSVC: "fatal error C1083: Cannot open include file:
    // 'openssl/ssl.h': No such file or directory".
    if (auto name = between(line, "Cannot open include file: '", "'")) {
      add(false, *name);
    } else if (auto clang = between(line, "fatal error: '", "' file not found")) {
      add(false, *clang);
    } else if (auto angled = between(line, "error: '", "' file not found with <angled>")) {
      add(false, *angled); // Clang, of one that `#include "..."` would find
    } else if (auto gcc = between(line, "fatal error: ", ": No such file or directory")) {
      add(false, *gcc);
    }
    // GNU ld: "cannot find -lssl"; lld: "unable to find library -lssl"; Apple's ld: "library
    // not found for -lssl" and "library 'ssl' not found"; MSVC: "LNK1104: cannot open file
    // 'ssl.lib'".
    for (const std::string_view head :
         {"cannot find -l", "unable to find library -l", "library not found for -l"}) {
      if (auto name = between(line, head, "")) {
        add(true, name->substr(0, name->find_first_of(": ")));
        break;
      }
    }
    if (auto name = between(line, "library '", "' not found")) add(true, *name);
    if (auto name = between(line, "LNK1104: cannot open file '", "'");
        name && lowered(*name).ends_with(".lib")) {
      add(true, name->substr(0, name->size() - 4));
    }
  }
  return files;
}

std::vector<std::string> failed_steps(std::string_view output) {
  std::string text = without_colour(output);
  std::ranges::replace(text, '\\', '/');
  std::vector<std::string> steps;
  for (const std::string_view line : lines_of(text)) {
    if (line.starts_with("FAILED: ")) steps.emplace_back();
    if (!steps.empty()) steps.back().append(line).append("\n");
  }
  if (steps.empty()) steps.push_back(std::move(text));
  return steps;
}

std::vector<MissingLookup> explaining_lookups(const std::vector<MissingLookup>& missing,
                                              const std::vector<MissingFile>& files) {
  const PackageNamer namer;
  std::vector<MissingLookup> out;
  for (const MissingFile& file : files) {
    const std::string name = lowered(file.name);
    const std::string base = name.substr(name.find_last_of("/\\") + 1);
    const std::optional<std::string> package = namer.package_for(
        file.name, file.library ? MissingLookup::Kind::library : MissingLookup::Kind::include_file);
    for (const MissingLookup& lookup : missing) {
      // What it looked for, as the build names it: the header or its file name, the library.
      const bool named = std::ranges::any_of(lookup.looked_for, [&](const std::string& word) {
        const std::string looked = lowered(word);
        if (looked == name || looked == base) return true;
        const std::vector<std::string> spellings = file.library ? candidates(word)
                                                                 : std::vector<std::string>{};
        return std::ranges::find(spellings, name) != spellings.end();
      });
      if ((named || (package && lookup.package == *package)) &&
          std::ranges::find_if(out, [&](const MissingLookup& m) {
            return m.kind == lookup.kind && m.name == lookup.name;
          }) == out.end()) {
        out.push_back(lookup);
      }
    }
  }
  return out;
}

std::string lacking_help(const std::vector<MissingFile>& files,
                         const std::vector<std::string>& prefixes, std::string_view os_release) {
  std::map<std::string, std::vector<std::string>> lacking; // by package
  for (const std::string& prefix : prefixes) {
    if (auto meta = parse_meta(read_file(fs::path(prefix) / names::entry_meta).value_or(""));
        meta && !meta->platform_lacks.empty()) {
      lacking[meta->name] = std::move(meta->platform_lacks);
    }
  }
  if (lacking.empty()) return {};
  const PackageNamer namer;
  for (const MissingFile& file : files) {
    const auto package = namer.package_for(
        file.name, file.library ? MissingLookup::Kind::library : MissingLookup::Kind::include_file);
    if (const auto entry = lacking.find(package.value_or("")); entry != lacking.end()) {
      return "`" + entry->first + "` was built without what needs " +
             deps::platform_lacks_text(entry->second) + ", which this machine does not have: " +
             deps::platform_lacks_help(entry->second, os_release);
    }
  }
  return {};
}

Lookups configured_lookups(const fs::path& build_dir, const PackageNamer& namer) {
  Lookups lookups;
  lookups.build_dir = build_dir;
  lookups.requests = configured_requests(build_dir);
  lookups.downloads = recorded_downloads(build_dir / names::project_hook_dir);
  lookups.modules = found_modules(build_dir);
  lookups.variables = read_machine_variables(build_dir / names::project_hook_dir);
  lookups.missing = missing_among(build_dir, lookups.requests, {}, namer);
  if (wrapped::has_reply(build_dir)) {
    if (auto subprojects = wrapped::subprojects(build_dir)) {
      lookups.subprojects = std::move(*subprojects);
    }
  }
  return lookups;
}

namespace {

// The toolchain file plain CMake uses for the project when it is given `chained` (or none), when
// the project's own files choose another: endless-sky sets vcpkg's in a way that gives way to
// mud's, so that a configure with mud's shows nothing. Empty when they choose none. `plain` is the
// command of a plain configure; this one stops where the project() call would read the file.
std::string own_toolchain(const fs::path& project_root, const fs::path& build_dir,
                          const fs::path& chained, Command plain) {
  if (read_file(project_root / "CMakeLists.txt").value_or("").find("CMAKE_TOOLCHAIN_FILE") ==
      std::string::npos) {
    return {};
  }
  const fs::path answer = build_dir / "toolchain.txt";
  const fs::path ask = build_dir / "ask.cmake";
  if (!write_file(ask, "file(WRITE [==[" + answer.generic_string() +
                           "]==] \"${CMAKE_TOOLCHAIN_FILE}\")\nmessage(FATAL_ERROR \"asked\")\n")) {
    return {};
  }
  plain.args.push_back("-DCMAKE_PROJECT_INCLUDE_BEFORE=" + ask.generic_string());
  detail(display(plain));
  (void)capture(plain);
  const std::string chosen = read_file(answer).value_or("");
  return chosen == chained.generic_string() ? std::string() : chosen;
}

// Why an isolated build would not build a project whose observing configure in `build_dir` went
// through: what its checks refuse (wrapped.md, "Checks before configuring" and "The toolchain and
// hook checks"). Empty when nothing.
std::string isolated_build_obstacle(const fs::path& project_root, const Tools& tools,
                                    const std::string& own_toolchain) {
  const std::string root = "CMakeLists.txt";
  const std::string text = read_file(project_root / root).value_or("");
  if (const auto checked = wrapped::check(text, root, tools.cmake_version,
                                          tool_allowlist(!tools.python.empty()));
      !checked) {
    return checked.error().message;
  }
  if (!own_toolchain.empty()) {
    return "it chooses the toolchain file `" + own_toolchain + "` itself";
  }
  return {};
}

// The modules the project's own CMake files import with CMake's cmake_pkg_config(), which
// leaves no trace in the cache: `cmake_pkg_config(IMPORT|EXTRACT|POPULATE <module> ...)`. Build
// folders, `.mud` and `.git` are not read.
std::vector<std::string> cmake_pkg_config_modules(const fs::path& project_root) {
  std::vector<std::string> modules;
  std::error_code error;
  for (fs::recursive_directory_iterator it(project_root, error), end; !error && it != end;
       it.increment(error)) {
    const fs::path& path = it->path();
    const std::string file = path.filename().string();
    if (it->is_directory(error)) {
      if (file == names::project_dir || file == ".git" ||
          fs::exists(path / "CMakeCache.txt", error)) {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (file != "CMakeLists.txt" && !file.ends_with(".cmake")) continue;
    const std::string text = lowered(read_file(path).value_or(""));
    for (std::size_t at = text.find("cmake_pkg_config"); at != std::string::npos;
         at = text.find("cmake_pkg_config", at + 1)) {
      std::size_t i = at + 16;
      const auto skip = [&] {
        while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i;
      };
      skip();
      if (i >= text.size() || text[i] != '(') continue;
      ++i;
      skip();
      bool import = false;
      for (const std::string_view word : {"import", "extract", "populate"}) {
        if (text.compare(i, word.size(), word) == 0) {
          i += word.size();
          import = true;
          break;
        }
      }
      if (!import) continue;
      skip();
      std::size_t stop = i;
      while (stop < text.size() && (std::isalnum(static_cast<unsigned char>(text[stop])) ||
                                    std::string_view("_.+-").find(text[stop]) !=
                                        std::string_view::npos)) {
        ++stop;
      }
      if (stop > i) {
        // As the project spells it: the text was lowered only to find the command.
        std::string module = read_file(path).value_or("").substr(i, stop - i);
        if (std::ranges::find(modules, module) == modules.end()) modules.push_back(module);
      }
    }
  }
  return modules;
}

void remove_quietly(const fs::path& path) {
  std::error_code error;
  fs::remove_all(path, error);
}

} // namespace

std::optional<ProjectToolchain> find_project_toolchain(const fs::path& project_root,
                                                       bool without_preset) {
  if (auto entry = preset_toolchain(project_root);
      entry && (!without_preset || entry->starts_with("$env{"))) {
    return ProjectToolchain{*entry, "CMakePresets.json"};
  }
  if (const auto value = get_env("CMAKE_TOOLCHAIN_FILE")) {
    if (auto entry = toolchain_entry(project_root, *value)) {
      return ProjectToolchain{*entry, "CMAKE_TOOLCHAIN_FILE"};
    }
  }
  std::error_code error;
  if (fs::is_regular_file(project_root / "vcpkg.json", error)) {
    // VCPKG_ROOT only: CI images set VCPKG_INSTALLATION_ROOT whether or not the project uses
    // vcpkg there. And a Visual Studio prompt sets VCPKG_ROOT, to a vcpkg of its own, which is not
    // the one a project uses that brings its own (endless-sky).
    const std::string root_text = read_file(project_root / "CMakeLists.txt").value_or("");
    if (auto entry =
            wrapped::brings_own_vcpkg(root_text)
                ? std::nullopt
                : toolchain_entry(project_root, "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake")) {
      return ProjectToolchain{*entry, "VCPKG_ROOT"};
    }
  }
  for (const char* folder :
       {"build", "build/generators", "build/Release/generators", "build/Debug/generators"}) {
    const std::string file = std::string(folder) + "/conan_toolchain.cmake";
    if (fs::is_regular_file(project_root / file, error)) {
      return ProjectToolchain{file, "Conan"};
    }
  }
  return std::nullopt;
}

Result<Observation> observe(const fs::path& project_root,
                            const std::optional<std::string>& toolchain,
                            const std::map<std::string, OptionValue>& options) {
  fs::path chained;
  if (toolchain) {
    auto resolved = resolve_toolchain(project_root, *toolchain);
    if (!resolved) return std::unexpected(resolved.error());
    chained = std::move(*resolved);
  }
  auto tools = ensure_tools();
  if (!tools) return std::unexpected(tools.error());
  auto compiler = detect_compiler();
  if (!chained.empty()) {
    auto target = target_compiler(chained, {}, compiler ? &*compiler : nullptr, *tools);
    if (!target) return std::unexpected(target.error());
    if (*target) compiler = std::move(**target);
  }
  if (!compiler) return std::unexpected(compiler.error());
  auto home = home_dir();
  if (!home) return std::unexpected(home.error());
  auto hook_file = install_hook(*home);
  if (!hook_file) return std::unexpected(hook_file.error());
  auto hook = hook_state(Graph{}, *tools, *compiler);
  if (!hook) return std::unexpected(hook.error());

  const fs::path dir = project_root / names::project_dir;
  std::error_code error;
  const bool had_dir = fs::exists(dir, error);
  const fs::path build_dir = dir / "observe";
  const fs::path plain_dir = dir / "observe-plain";
  // Whatever happens, nothing of the observation stays. Declared before the project lock, so that
  // the lock is let go of first and `.mud` can go too.
  struct Cleanup {
    fs::path dir, build_dir, plain_dir;
    bool had_dir;
    bool armed = false; // only once `.mud` is known not to be a link
    ~Cleanup() {
      if (!armed) return;
      remove_quietly(build_dir);
      remove_quietly(plain_dir);
      if (!had_dir) remove_quietly(dir);
    }
  } cleanup{dir, build_dir, plain_dir, had_dir};
  // `.mud` as every command takes it: refused when it is a link (generated-cmake.md).
  auto lock = lock_project(project_root);
  if (!lock) return std::unexpected(lock.error());
  cleanup.armed = true;
  remove_quietly(build_dir);
  remove_quietly(plain_dir);

  // Every lookup goes to the machine: what is found there is what the project uses today.
  const std::map<std::string, std::string> user = inherited_environment();
  // On Linux the hook's judgement of what find_library and kin find under /usr stays on: what it
  // refuses is what the project's own calls find only on the machine. Inside find_package, where
  // everything is the machine's, it is off.
  hook->machine = {"*"};
  hook->machine_variables = {"*"};
  hook->observe = true;
  set_machine_environment(*hook, user);
  hook->machine_pkg_config = machine_pkg_config_program(user);
  const fs::path hook_dir = build_dir / names::project_hook_dir;
  if (auto written = write_hook_state(hook_dir, *hook); !written) {
    return std::unexpected(written.error());
  }
  if (auto written = write_file(wrapped::query_file(build_dir), ""); !written) {
    return std::unexpected(written.error());
  }
  const Profile profile = make_profile(*compiler, *tools, ProfileName::dev, 20, false);
  const fs::path toolchain_path = build_dir / "toolchain.cmake";
  if (auto written =
          write_file(toolchain_path, toolchain_file(profile, false, chained, wrapped_error_file));
      !written) {
    return std::unexpected(written.error());
  }

  // pkg-config as the user runs it: their program, their search path.
  std::map<std::string, std::string> env = build_environment(*compiler);
  add_user_programs(env);
  if (compiler->target) {
    for (const auto& [name, value] : compiler->target->environment) env[name] = value;
  }
  for (const char* name : {"PKG_CONFIG_PATH", "PKG_CONFIG_LIBDIR", "PKG_CONFIG_SYSROOT_DIR"}) {
    if (const auto it = user.find(name); it != user.end()) env[name] = it->second;
  }
  if (!hook->machine_pkg_config.empty()) {
    env["PKG_CONFIG"] = pkg_config_value(hook->machine_pkg_config);
  }

  Command configure;
  configure.program = tools->cmake;
  configure.base_env = env;
  configure.args = {"-S", project_root.generic_string(), "-B", build_dir.generic_string(),
                    "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.generic_string(),
                    "-DCMAKE_TOOLCHAIN_FILE=" + toolchain_path.generic_string(),
                    "-DCMAKE_BUILD_TYPE=" + profile.build_type,
                    "-DMUD_PROFILE=dev"};
  std::vector<std::string> own_options;
  for (const auto& [name, value] : options) own_options.push_back("-D" + name + "=" + option_text(value));
  configure.args.insert(configure.args.begin() + 4, own_options.begin(), own_options.end());
  for (std::string& argument : hook_arguments(*hook_file, hook_dir, {})) {
    configure.args.push_back(std::move(argument));
  }
  if (!tools->python.empty()) {
    for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
      configure.args.push_back("-D" + std::string(name) + "=" + tools->python.generic_string());
    }
  }
  // Not CPM_USE_LOCAL_PACKAGES, which a build has: CPM.cmake would take from the machine what it
  // downloads without mud, and the project gets targets it does not know (tracy's zstd).
  configure.args.push_back("-DCMAKE_POLICY_VERSION_MINIMUM=3.5");
  configure.args.push_back("--no-warn-unused-cli");
  detail(display(configure));
  auto result = capture(configure);
  if (!result) return std::unexpected(result.error());
  (void)write_file(configure_output_file(hook_dir), result->out + result->err);

  Observation observation;
  observation.configured = result->exit_code == 0;
  observation.lookups = configured_lookups(build_dir, PackageNamer{});
  // cmake_pkg_config() modules the machine's pkg-config has are its to give, as
  // pkg_check_modules ones are.
  if (const std::vector<std::string> imported = cmake_pkg_config_modules(project_root);
      !imported.empty()) {
    if (auto copied = machine_pkg_config(build_dir / "cmake-pkg-config", imported, user)) {
      for (const std::string& module : imported) {
        if (std::ranges::find(copied->modules, module) != copied->modules.end() &&
            std::ranges::find(observation.lookups.modules, module, &FoundModule::name) ==
                observation.lookups.modules.end()) {
          observation.lookups.modules.push_back({module, ""});
        }
      }
    }
  }

  // Plain CMake, as the user would run it here and an open build does.
  Command plain;
  plain.program = tools->cmake;
  plain.base_env = open_environment(*compiler, *tools);
  plain.args = {"-S", project_root.generic_string(), "-B", plain_dir.generic_string(),
                "-G", "Ninja",
                "-DCMAKE_MAKE_PROGRAM=" + tools->ninja.generic_string(),
                "-DCMAKE_BUILD_TYPE=" + profile.build_type};
  plain.args.insert(plain.args.begin() + 4, own_options.begin(), own_options.end());
  if (!compiler->target) {
    plain.args.push_back("-DCMAKE_C_COMPILER=" + compiler->cc.generic_string());
    plain.args.push_back("-DCMAKE_CXX_COMPILER=" + compiler->cxx.generic_string());
  }
  if (!chained.empty()) plain.args.push_back("-DCMAKE_TOOLCHAIN_FILE=" + chained.generic_string());
  if (observation.configured) {
    observation.obstacle =
        isolated_build_obstacle(project_root, *tools,
                                own_toolchain(project_root, build_dir, chained, plain));
    return observation;
  }
  // The toolchain check says what went wrong itself (toolchain.md, "A chained toolchain file").
  if (const auto text = read_file(build_dir / wrapped_error_file); text && !text->empty()) {
    const std::size_t newline = text->find('\n');
    std::string help = newline == std::string::npos ? "" : text->substr(newline + 1);
    while (!help.empty() && (help.back() == '\n' || help.back() == '\r')) help.pop_back();
    return fail(text->substr(0, newline), std::move(help), exit_usage);
  }

  // Whose failure is it?
  detail(display(plain));
  auto plain_result = capture(plain);
  if (!plain_result) return std::unexpected(plain_result.error());
  observation.plain_configured = plain_result->exit_code == 0;
  const Captured& failed = observation.plain_configured ? *result : *plain_result;
  // From CMake's first error, which explains the failure, else the end.
  const std::string all = failed.out + failed.err;
  const std::size_t first_error = all.find("CMake Error");
  observation.output = first_error == std::string::npos ? tail(all, 40)
                                                        : all.substr(first_error, 6000) + "\n";
  return observation;
}

std::optional<Lookups> last_configure(const fs::path& project_root, const PackageNamer& namer) {
  for (const char* profile : {"dev", "release"}) {
    const fs::path build_dir = last_work_dir(project_root) / "build" / profile;
    if (has_requests(build_dir / names::project_hook_dir)) return configured_lookups(build_dir, namer);
  }
  return std::nullopt;
}

} // namespace mud
