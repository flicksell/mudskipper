// The build key (store.md, "Build key"). Every structure a build is driven by is taken apart here
// by all of its fields: a field added to one does not compile until it is put into the key, or
// left out of it with the reason beside it.
#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "nlohmann/json.hpp"
#include "store/store.hpp"
#include "util/hash.hpp"

namespace mud {
namespace {

using Json = nlohmann::json; // keeps an object's keys sorted

// Without order or repetition, which say nothing in these lists.
std::vector<std::string> as_set(std::vector<std::string> names) {
  std::sort(names.begin(), names.end());
  names.erase(std::unique(names.begin(), names.end()), names.end());
  return names;
}

Json part_json(const SourcesPart& part) {
  const auto& [files, defines, links] = part;
  return {{"files", files}, {"defines", defines}, {"links", links}};
}

Json library_json(const SourcesLibrary& library) {
  const auto& [all, include, headers] = library;
  return {{"all", part_json(all)}, {"include", include}, {"headers", headers}};
}

Json sources_json(const SourcesRecipe& recipe) {
  const auto& [all, include, headers, platform, libraries, deps] = recipe;
  Json platforms = Json::object();
  for (const auto& [system, part] : platform) {
    platforms[system] = part_json(part);
  }
  Json others = Json::object();
  for (const auto& [name, library] : libraries) {
    others[name] = library_json(library);
  }
  return {{"all", part_json(all)},      {"include", include},  {"headers", headers},
          {"platform", platforms},      {"libraries", others}, {"deps", deps}};
}

Json commands_json(const CommandsRecipe& recipe) {
  const auto& [tools, deps, configure, build, install] = recipe;
  return {{"tools", tools},
          {"deps", deps},
          {"configure", configure},
          {"build", build},
          {"install", install}};
}

Json settings_json(const Settings& settings) {
  const auto& [options, unset_options, targets, subdir, find, module_only, components, aliases,
               find_variables, vendor, submodules, cpp, trim, build, deps, sources, commands] =
      settings;
  Json object{
      {"subdir", subdir},
      // What the entry's own packages are looked up as and with, which decides its metadata.
      {"find", as_set(find)},
      {"module_only", as_set(module_only)},
      {"components", as_set(components)},
      {"aliases", aliases},
      {"find_variables", find_variables},
      {"build", build.empty() ? "cmake" : build},
      {"deps", as_set(deps)},
  };
  if (sources) {
    object["sources"] = sources_json(*sources);
  }
  if (commands) {
    object["commands"] = commands_json(*commands);
  }
  (void)options;       // KeyInput::options holds them, with mud's own
  (void)unset_options; // applied when the settings were merged: not in `options`
  (void)targets;       // what is linked of the entry, not what is in it; a package built against
                       // it has them in KeyInput::given
  (void)vendor;        // KeyInput::vendor holds what each was pinned to
  (void)submodules;    // part of KeyInput::source
  (void)cpp;           // part of KeyInput::profile
  (void)trim;          // KeyInput::trimmed holds what it did
  return object;
}

// `question`: without what is known only once the package's dependencies and what it finds are.
Json key_object(const KeyInput& input, bool question) {
  const auto& [name, source, settings, options, vendor, tools, generated, profile, deps, given,
               trimmed, machine, host_programs] = input;
  Json object{
      {"mud_abi", mud_abi},     {"name", name},         {"source", source},
      {"settings", settings_json(settings)},            {"options", options},
      {"vendor", vendor},       {"tools", tools},       {"generated", generated},
      {"profile", profile},
  };
  if (question) {
    object["trim"] = trimmed.has_value();
    return object;
  }
  object["deps"] = deps;
  Json told = Json::object();
  for (const auto& [package, text] : given) {
    told[package] = Json::parse(text, nullptr, false);
  }
  object["given"] = std::move(told);
  object["trimmed"] = trimmed.value_or(std::map<std::string, std::string>{});
  Json found = Json::object();
  for (const auto& [what, identity] : machine) {
    if (!identity.empty()) { // not on the machine: built as on one that never had it
      found[what] = identity;
    }
  }
  object["machine"] = std::move(found);
  if (!host_programs.empty()) { // no other build has the member
    object["host_programs"] = host_programs;
  }
  return object;
}

std::string canonical(const Json& json) {
  return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}

} // namespace

std::string build_key_json(const KeyInput& input) { return canonical(key_object(input, false)); }

std::string build_key(const KeyInput& input) { return sha256_hex(build_key_json(input)); }

std::string resolution_id(const KeyInput& input) {
  return sha256_hex(canonical(key_object(input, true)));
}

std::string file_identity(const std::filesystem::path& path) {
  std::error_code error;
  const std::filesystem::file_status status = std::filesystem::status(path, error);
  if (!std::filesystem::exists(status)) {
    return {};
  }
  if (!std::filesystem::is_regular_file(status)) {
    return "folder"; // what a build took out of it, it found by a path of its own
  }
  const auto hash = sha256_file(path);
  return hash ? "sha256:" + short_key(*hash) : "unreadable";
}

std::string tool_identity(const std::filesystem::path& path) {
  std::string identity = file_identity(path);
  return identity.starts_with("sha256:") ? identity : path.generic_string() + " " + identity;
}

} // namespace mud
