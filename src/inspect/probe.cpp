// Target discovery by probe project.
// See docs/contracts/interception.md, "Target discovery".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

#include "intercept/intercept.hpp"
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
  fs::path out = path.lexically_normal();
  while (out.has_relative_path() && !out.parent_path().empty() &&
         (out.filename().empty() || out.filename() == ".")) {
    out = out.parent_path();
  }
  return out;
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
  if (filename.ends_with(".cmake")) {
    const std::string lower = ascii_lower(stem);
    if (lower.ends_with("-version") || lower.ends_with("version")) {
      return std::nullopt;
    }
  }
  return std::string(stem);
}

// Step 1: find every *Config.cmake, *-config.cmake and .cps file under `prefix`.
Result<std::vector<DiscoveredConfig>> find_config_packages(const fs::path& prefix) {
  std::error_code error;
  if (!fs::exists(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? error.message() : "folder does not exist"));
  }
  if (!fs::is_directory(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? error.message() : "it is not a folder"));
  }

  const fs::path abs_prefix = fs::absolute(prefix, error);
  if (error) {
    return fail("cannot inspect " + prefix.string() + ": " + error.message());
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
      const fs::path dir_abs = it->path().parent_path();
      found.push_back(DiscoveredConfig{std::move(*pkg_name), generic_relative(dir_abs, root),
                                       dir_abs});
    }
  }
  if (error) {
    return fail("cannot inspect " + root.string() + ": " + error.message());
  }

  std::sort(found.begin(), found.end(), [](const DiscoveredConfig& a, const DiscoveredConfig& b) {
    if (a.find != b.find) {
      return a.find < b.find;
    }
    return a.config_dir_rel < b.config_dir_rel;
  });

  // Keep one config entry per case-insensitive package name.
  std::vector<DiscoveredConfig> unique;
  std::unordered_set<std::string> seen;
  for (DiscoveredConfig& cfg : found) {
    if (seen.insert(ascii_lower(cfg.find)).second) {
      unique.push_back(std::move(cfg));
    }
  }
  return unique;
}

std::vector<std::string> build_alias_candidates(const KnownPackage& entry,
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
  return std::vector<std::string>(candidates.begin(), candidates.end());
}

std::string build_probe_cmakelists(const std::vector<ProbeLookup>& lookups,
                                   const std::vector<std::string>& alias_candidates) {
  std::string text;
  text += "cmake_minimum_required(VERSION 3.28)\n";
  text += "project(mudprobe LANGUAGES C CXX)\n";
  for (const ProbeLookup& lk : lookups) {
    text += "find_package(" + cmake_quoted(lk.find) +
            (lk.module_mode ? " MODULE QUIET)\n" : " CONFIG QUIET)\n");
  }
  text += "get_directory_property(_mud_imported IMPORTED_TARGETS)\n";
  text += "set(_mud_targets_out \"\")\n";
  text += "foreach(_mud_t IN LISTS _mud_imported)\n";
  text += "  get_target_property(_mud_type \"${_mud_t}\" TYPE)\n";
  text += "  string(APPEND _mud_targets_out \"${_mud_t}\\t${_mud_type}\\n\")\n";
  text += "endforeach()\n";
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/targets.tsv\" \"${_mud_targets_out}\")\n";
  text += "set(_mud_aliases_out \"\")\n";
  if (!alias_candidates.empty()) {
    text += "foreach(_mud_t IN ITEMS";
    for (const std::string& candidate : alias_candidates) {
      text += ' ';
      text += cmake_quoted(candidate);
    }
    text += ")\n";
    text += "  if(TARGET \"${_mud_t}\")\n";
    text += "    get_target_property(_mud_aliased \"${_mud_t}\" ALIASED_TARGET)\n";
    text += "    if(NOT \"${_mud_aliased}\" STREQUAL \"_mud_aliased-NOTFOUND\" AND NOT "
            "\"${_mud_aliased}\" STREQUAL \"\")\n";
    text += "      get_target_property(_mud_type \"${_mud_t}\" TYPE)\n";
    text += "      string(APPEND _mud_aliases_out \"${_mud_t}\\t${_mud_aliased}\\t${_mud_type}\\n\")\n";
    text += "    endif()\n";
    text += "  endif()\n";
    text += "endforeach()\n";
  }
  text += "file(WRITE \"${CMAKE_BINARY_DIR}/aliases.tsv\" \"${_mud_aliases_out}\")\n";
  return text;
}

struct AliasInfo {
  std::string aliased_target;
  std::string type;
};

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

struct PassResult {
  int exit_code = 0;
  std::string error_excerpt;
  std::vector<ExportedPackage> packages;
};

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

  if (auto written = write_file(src_dir / "CMakeLists.txt",
                                build_probe_cmakelists(lookups, alias_candidates));
      !written) {
    return std::unexpected(written.error());
  }

  // Build HookState: what the entry was built against, plus the entry itself.
  HookState state = request.visible;
  KnownPackage self_pkg = request.entry;
  self_pkg.prefix = abs_prefix;
  self_pkg.names.clear();
  std::unordered_set<std::string> added_names;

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

  std::vector<fs::path> prefixes;
  prefixes.reserve(state.known.size());
  for (const KnownPackage& known : state.known) {
    prefixes.push_back(known.prefix);
  }

  Command cmd;
  cmd.program = request.tools.cmake;
  cmd.args = {
      "-S",
      src_dir.string(),
      "-B",
      build_dir.string(),
      "-G",
      "Ninja",
      "-DCMAKE_MAKE_PROGRAM=" + request.tools.ninja.string(),
  };
  if (!request.toolchain_file.empty()) {
    cmd.args.push_back("-DCMAKE_TOOLCHAIN_FILE=" + request.toolchain_file.string());
  }
  if (!request.build_type.empty()) {
    cmd.args.push_back("-DCMAKE_BUILD_TYPE=" + request.build_type);
  }
  const std::vector<std::string> hargs = hook_arguments(request.hook_file, hook_dir, prefixes);
  cmd.args.insert(cmd.args.end(), hargs.begin(), hargs.end());
  if (!request.tools.python.empty()) {
    const std::string py = request.tools.python.string();
    cmd.args.push_back("-DPython3_EXECUTABLE=" + py);
    cmd.args.push_back("-DPython_EXECUTABLE=" + py);
    cmd.args.push_back("-DPYTHON_EXECUTABLE=" + py);
  }
  cmd.args.push_back("--no-warn-unused-cli");
  if (!request.environment.empty()) {
    cmd.base_env = request.environment;
  }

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
    if (requests->empty()) {
      return fail("probe configure failed: " + excerpt);
    }
    result.error_excerpt = excerpt;
    return result;
  }

  std::map<std::string, std::string> target_types;
  if (auto tsv = read_file(build_dir / "targets.tsv")) {
    target_types = parse_targets_tsv(*tsv);
  }
  std::map<std::string, AliasInfo> aliases;
  if (auto atsv = read_file(build_dir / "aliases.tsv")) {
    aliases = parse_aliases_tsv(*atsv);
  }

  auto requests = read_requests(hook_dir);
  if (!requests) {
    return std::unexpected(requests.error());
  }

  for (const ProbeLookup& lk : lookups) {
    const std::string wanted_lower = ascii_lower(lk.find);
    bool found = false;
    std::set<std::string> owned_targets;

    for (const Request& req : *requests) {
      if (req.kind != Request::Kind::find_package) {
        continue;
      }
      if (req.answer != Request::Answer::store) {
        continue;
      }
      if (ascii_lower(req.name) != wanted_lower) {
        continue;
      }
      if (req.found) {
        found = true;
      }
      for (const std::string& target : req.targets) {
        owned_targets.insert(target);
      }
    }

    if (!found) {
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
    result.packages.push_back(std::move(pkg));
  }

  return result;
}

} // namespace

Result<Discovery> discover_targets(const ProbeRequest& request) {
  std::error_code error;
  fs::remove_all(request.work_dir, error);
  if (error) {
    return fail("cannot empty probe folder " + request.work_dir.string() + ": " + error.message());
  }
  fs::create_directories(request.work_dir, error);
  if (error) {
    return fail("cannot create probe folder " + request.work_dir.string() + ": " + error.message());
  }

  // Step 1: discover installed config and .cps files under the prefix.
  if (request.entry.prefix.empty()) {
    return fail("cannot inspect prefix: path is empty");
  }
  const fs::path abs_prefix = normalize_path(fs::absolute(request.entry.prefix, error));
  if (error) {
    return fail("cannot inspect " + request.entry.prefix.string() + ": " + error.message());
  }
  auto configs = find_config_packages(abs_prefix);
  if (!configs) {
    return std::unexpected(configs.error());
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
    if (module_only_lower.contains(ascii_lower(cfg.find))) {
      continue;
    }
    config_lookups.push_back(
        ProbeLookup{cfg.find, /*module_mode=*/false, cfg.config_dir_rel, cfg.config_dir_abs});
  }

  const std::vector<std::string> alias_candidates =
      build_alias_candidates(request.entry, *configs);

  Discovery discovery;

  // Steps 2-4: probe config packages together; on failure, retry one package at a time.
  if (!config_lookups.empty()) {
    auto batch = run_probe_pass(request, abs_prefix, request.work_dir / "config", config_lookups,
                                *configs, module_only_lower, entry_names, alias_candidates,
                                /*module_pass=*/false);
    if (!batch) {
      return std::unexpected(batch.error());
    }
    if (batch->exit_code == 0) {
      discovery.packages = std::move(batch->packages);
    } else if (config_lookups.size() == 1) {
      discovery.broken.push_back(
          BrokenConfig{config_lookups[0].find, std::move(batch->error_excerpt)});
    } else {
      for (std::size_t i = 0; i < config_lookups.size(); ++i) {
        const std::vector<ProbeLookup> single = {config_lookups[i]};
        auto one = run_probe_pass(request, abs_prefix,
                                  request.work_dir / ("config-" + std::to_string(i)), single,
                                  *configs, module_only_lower, entry_names, alias_candidates,
                                  /*module_pass=*/false);
        if (!one) {
          return std::unexpected(one.error());
        }
        if (one->exit_code != 0) {
          discovery.broken.push_back(
              BrokenConfig{config_lookups[i].find, std::move(one->error_excerpt)});
        } else {
          for (ExportedPackage& pkg : one->packages) {
            discovery.packages.push_back(std::move(pkg));
          }
        }
      }
    }
  }

  // Step 5: probe `find` names that no config file answered, in Module mode.
  std::unordered_set<std::string> answered_lower;
  for (const ExportedPackage& pkg : discovery.packages) {
    answered_lower.insert(ascii_lower(pkg.find));
  }

  std::vector<ProbeLookup> module_lookups;
  for (const KnownName& kn : entry_names) {
    if (answered_lower.contains(ascii_lower(kn.find))) {
      continue;
    }
    module_lookups.push_back(ProbeLookup{kn.find, /*module_mode=*/true, std::string{}, {}});
  }

  if (!module_lookups.empty()) {
    auto mod_batch = run_probe_pass(request, abs_prefix, request.work_dir / "module",
                                    module_lookups, *configs, module_only_lower, entry_names,
                                    alias_candidates, /*module_pass=*/true);
    if (!mod_batch) {
      return std::unexpected(mod_batch.error());
    }
    if (mod_batch->exit_code == 0) {
      for (ExportedPackage& pkg : mod_batch->packages) {
        discovery.packages.push_back(std::move(pkg));
      }
    } else if (module_lookups.size() > 1) {
      for (std::size_t i = 0; i < module_lookups.size(); ++i) {
        const std::vector<ProbeLookup> single = {module_lookups[i]};
        auto one = run_probe_pass(request, abs_prefix,
                                  request.work_dir / ("module-" + std::to_string(i)), single,
                                  *configs, module_only_lower, entry_names, alias_candidates,
                                  /*module_pass=*/true);
        if (!one) {
          return std::unexpected(one.error());
        }
        if (one->exit_code == 0) {
          for (ExportedPackage& pkg : one->packages) {
            discovery.packages.push_back(std::move(pkg));
          }
        }
      }
    }
  }

  std::sort(discovery.packages.begin(), discovery.packages.end(),
            [](const ExportedPackage& a, const ExportedPackage& b) {
              if (a.module_mode != b.module_mode) {
                return !a.module_mode;
              }
              return a.find < b.find;
            });
  std::sort(discovery.broken.begin(), discovery.broken.end(),
            [](const BrokenConfig& a, const BrokenConfig& b) { return a.find < b.find; });

  return discovery;
}

} // namespace mud
