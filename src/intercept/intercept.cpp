#include "intercept/intercept.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "util/embedded.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"

namespace mud {

namespace {

namespace fs = std::filesystem;

constexpr std::string_view hook_resource = "src/intercept/mud-hook.cmake";
constexpr std::string_view state_file = "state.cmake"; // read by the hook
constexpr std::string_view log_file = "requests.json"; // written by the hook

// A CMake quoted argument holding `text` exactly.
std::string quoted(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '\\' || c == '"' || c == '$') {
      out += '\\';
    }
    out += c;
  }
  out += '"';
  return out;
}

std::string path_text(const fs::path& path) { return path.generic_string(); }

std::string joined(const std::vector<std::string>& items, std::string_view separator) {
  std::string out;
  for (std::size_t i = 0; i < items.size(); ++i) {
    if (i > 0) {
      out += separator;
    }
    out += items[i];
  }
  return out;
}

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// A list element must not contain the separator CMake splits lists on.
Result<void> check_list_item(std::string_view item, std::string_view what) {
  if (item.find(';') != std::string_view::npos) {
    return fail("cannot pass " + std::string(what) + " '" + std::string(item) +
                "' to the dependency hook: it contains ';'");
  }
  return {};
}

class StateWriter {
public:
  void set(const std::string& variable, std::string_view value) {
    text_ += "set(" + variable + " " + quoted(value) + ")\n";
  }
  Result<void> set_list(const std::string& variable, const std::vector<std::string>& items,
                        std::string_view what) {
    for (const std::string& item : items) {
      if (auto checked = check_list_item(item, what); !checked) {
        return checked;
      }
    }
    set(variable, joined(items, ";"));
    return {};
  }
  const std::string& text() const { return text_; }

private:
  std::string text_ = "# Written by mud for the dependency hook of one configure.\n";
};

std::vector<std::string> indexes(std::size_t count) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < count; ++i) {
    out.push_back(std::to_string(i));
  }
  return out;
}

Result<std::string> state_text(const HookState& state) {
  StateWriter out;
  std::vector<std::string> packages;
  std::vector<std::string> names_lower;
  std::vector<std::string> name_packages;
  std::vector<std::string> url_keys;
  std::vector<std::string> url_packages;
  std::size_t name_count = 0;

  for (std::size_t p = 0; p < state.known.size(); ++p) {
    const KnownPackage& package = state.known[p];
    const std::string prefix = "MUD_PKG_" + std::to_string(p) + "_";
    packages.push_back(lower(package.name));
    out.set(prefix + "NAME", package.name);
    out.set(prefix + "PREFIX", path_text(package.prefix));
    out.set(prefix + "SOURCE", path_text(package.source_dir));

    std::vector<std::string> spelled;
    for (const KnownName& name : package.names) {
      if (std::ranges::find(names_lower, lower(name.find)) != names_lower.end()) {
        return fail("cannot pass CMake package name '" + name.find +
                    "' to the dependency hook twice (package " + package.name + ")");
      }
      const std::string name_prefix = "MUD_NAME_" + std::to_string(name_count) + "_";
      out.set(name_prefix + "DIR", name.config_dir.empty() ? "" : path_text(name.config_dir));
      out.set(name_prefix + "MODULE_ONLY", name.module_only ? "TRUE" : "FALSE");
      spelled.push_back(name.find);
      names_lower.push_back(lower(name.find));
      name_packages.push_back(std::to_string(p));
      ++name_count;
    }
    if (auto ok = out.set_list(prefix + "NAMES", spelled, "CMake package name"); !ok) {
      return std::unexpected(ok.error());
    }
    if (auto ok = out.set_list(prefix + "BUILT_AGAINST", package.built_against,
                               "CMake package name");
        !ok) {
      return std::unexpected(ok.error());
    }
    for (const std::string& url : package.urls) {
      url_keys.push_back(url);
      url_packages.push_back(std::to_string(p));
    }

    std::size_t i = 0;
    for (const auto& [alias, target] : package.aliases) {
      out.set(prefix + "ALIAS_" + std::to_string(i) + "_NAME", alias);
      out.set(prefix + "ALIAS_" + std::to_string(i) + "_TARGET", target);
      ++i;
    }
    out.set(prefix + "ALIASES", joined(indexes(package.aliases.size()), ";"));
    i = 0;
    for (const auto& [variable, value] : package.find_variables) {
      out.set(prefix + "VARIABLE_" + std::to_string(i) + "_NAME", variable);
      out.set(prefix + "VARIABLE_" + std::to_string(i) + "_VALUE", value);
      ++i;
    }
    out.set(prefix + "VARIABLES", joined(indexes(package.find_variables.size()), ";"));
  }

  const std::pair<const char*, const std::vector<std::string>*> lists[] = {
      {"MUD_PACKAGES", &packages},           {"MUD_NAMES_LOWER", &names_lower},
      {"MUD_NAME_PKG", &name_packages},      {"MUD_URL_KEYS", &url_keys},
      {"MUD_URL_PKGS", &url_packages},       {"MUD_SYSTEM_ALLOWLIST", &state.system_allowlist},
      {"MUD_TOOL_ALLOWLIST", &state.tool_allowlist},
  };
  for (const auto& [variable, items] : lists) {
    if (auto ok = out.set_list(variable, *items, "name or URL"); !ok) {
      return std::unexpected(ok.error());
    }
  }
  return out.text();
}

Result<Request::Answer> parse_answer(std::string_view text) {
  using Answer = Request::Answer;
  if (text == "store") {
    return Answer::store;
  }
  if (text == "store-rejected") {
    return Answer::store_rejected;
  }
  if (text == "system") {
    return Answer::system;
  }
  if (text == "tool") {
    return Answer::tool;
  }
  if (text == "not-found") {
    return Answer::not_found;
  }
  return fail("unknown answer '" + std::string(text) + "'");
}

Result<Request> parse_request(const nlohmann::json& json) {
  if (!json.is_object()) {
    return fail("a record is not an object");
  }
  const auto text = [&](const char* key) -> Result<std::string> {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_string()) {
      return fail(std::string("field '") + key + "' is missing or not a string");
    }
    return it->get<std::string>();
  };
  const auto flag = [&](const char* key) -> Result<bool> {
    const auto it = json.find(key);
    if (it == json.end() || !it->is_boolean()) {
      return fail(std::string("field '") + key + "' is missing or not a boolean");
    }
    return it->get<bool>();
  };

  Request request;
  auto kind = text("kind");
  auto name = text("name");
  auto required = flag("required");
  auto quiet = flag("quiet");
  auto mode = text("mode");
  auto version = text("version");
  auto url = text("url");
  auto from = text("from");
  auto answer_text = text("answer");
  auto found = flag("found");
  for (const auto* part : {&kind, &name, &mode, &version, &url, &from, &answer_text}) {
    if (!*part) {
      return std::unexpected(part->error());
    }
  }
  for (const auto* part : {&required, &quiet, &found}) {
    if (!*part) {
      return std::unexpected(part->error());
    }
  }
  if (*kind == "find_package") {
    request.kind = Request::Kind::find_package;
  } else if (*kind == "FetchContent") {
    request.kind = Request::Kind::fetch_content;
  } else {
    return fail("unknown kind '" + *kind + "'");
  }
  auto answer = parse_answer(*answer_text);
  if (!answer) {
    return std::unexpected(answer.error());
  }
  const auto targets = json.find("targets");
  if (targets == json.end() || !targets->is_array()) {
    return fail("field 'targets' is missing or not an array");
  }
  for (const nlohmann::json& target : *targets) {
    if (!target.is_string()) {
      return fail("a target is not a string");
    }
    request.targets.push_back(target.get<std::string>());
  }
  request.name = *name;
  request.required = *required;
  request.quiet = *quiet;
  request.mode = *mode;
  request.version = *version;
  // Absent from a record of a lookup that names no components.
  if (const auto components = json.find("components"); components != json.end()) {
    if (!components->is_array()) {
      return fail("field 'components' is not an array");
    }
    for (const nlohmann::json& component : *components) {
      if (!component.is_string()) {
        return fail("a component is not a string");
      }
      request.components.push_back(component.get<std::string>());
    }
  }
  request.url = *url;
  request.from = *from;
  request.answer = *answer;
  request.found = *found;
  return request;
}

} // namespace

std::vector<std::string> system_allowlist(Os os) {
  std::vector<std::string> names = {"Threads", "OpenGL", "OpenMP"};
  if (os == Os::linux_os) {
    names.insert(names.end(), {"X11", "Wayland", "ALSA", "PulseAudio", "PipeWire", "EGL", "GLX",
                               "udev", "DBus1", "xkbcommon"});
  }
  return names;
}

std::vector<std::string> tool_allowlist(bool python_chosen) {
  std::vector<std::string> names = {"PkgConfig", "Git", "Perl"};
  if (python_chosen) {
    names.insert(names.end(), {"Python3", "Python", "PythonInterp"});
  }
  return names;
}

Result<fs::path> install_hook(const fs::path& home) {
  const std::optional<std::string_view> hook = embedded_file(hook_resource);
  if (!hook) {
    return fail("the dependency hook is missing from this build of mud");
  }
  const std::string id = sha256_hex(*hook).substr(0, 16);
  const fs::path path = home / "hook" / ("mud-hook-" + id + ".cmake");
  std::error_code error;
  if (fs::is_regular_file(path, error)) {
    return path;
  }
  if (auto written = write_file(path, *hook); !written) {
    return std::unexpected(written.error());
  }
  return path;
}

Result<void> write_hook_state(const fs::path& hook_dir, const HookState& state) {
  auto text = state_text(state);
  if (!text) {
    return std::unexpected(text.error());
  }
  std::error_code error;
  fs::create_directories(hook_dir, error);
  if (error) {
    return fail("cannot create " + hook_dir.string() + ": " + error.message());
  }
  fs::remove(hook_dir / log_file, error);
  if (error) {
    return fail("cannot remove " + (hook_dir / log_file).string() + ": " + error.message());
  }
  // Unchanged bytes keep their time: the hook includes this file, so CMake would otherwise
  // re-run a configure that has nothing new to learn.
  auto written = write_file_if_changed(hook_dir / state_file, *text);
  if (!written) {
    return std::unexpected(written.error());
  }
  return {};
}

Result<std::vector<Request>> read_requests(const fs::path& hook_dir) {
  const fs::path path = hook_dir / log_file;
  std::error_code error;
  if (!fs::exists(path, error)) {
    return std::vector<Request>{};
  }
  auto text = read_file(path);
  if (!text) {
    return std::unexpected(text.error());
  }
  const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (json.is_discarded() || !json.is_array()) {
    return fail("the dependency hook's request log " + path.string() + " does not parse");
  }
  std::vector<Request> requests;
  for (const nlohmann::json& record : json) {
    auto request = parse_request(record);
    if (!request) {
      return fail("the dependency hook's request log " + path.string() +
                  " does not parse: " + request.error().message);
    }
    requests.push_back(std::move(*request));
  }
  return requests;
}

std::vector<std::string> hook_arguments(const fs::path& hook_file, const fs::path& hook_dir,
                                        const std::vector<fs::path>& prefixes) {
  std::vector<std::string> args = {
      "-DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=" + path_text(hook_file),
      "-DMUD_HOOK_DIR=" + path_text(hook_dir),
  };
  if (!prefixes.empty()) {
    std::vector<std::string> texts;
    for (const fs::path& prefix : prefixes) {
      texts.push_back(path_text(prefix));
    }
    args.push_back("-DCMAKE_PREFIX_PATH=" + joined(texts, ";"));
  }
  return args;
}

Result<std::map<std::string, std::string>>
hook_environment(const fs::path& home, const std::vector<fs::path>& pkgconfig_dirs) {
#ifdef _WIN32
  constexpr std::string_view separator = ";";
#else
  constexpr std::string_view separator = ":";
#endif
  std::vector<std::string> dirs;
  for (const fs::path& dir : pkgconfig_dirs) {
    dirs.push_back(dir.string());
  }
  if (dirs.empty()) {
    const fs::path empty = home / "pkgconfig" / "empty";
    std::error_code error;
    fs::create_directories(empty, error);
    if (error) {
      return fail("cannot create " + empty.string() + ": " + error.message());
    }
    dirs.push_back(empty.string());
  }
  return std::map<std::string, std::string>{{"PKG_CONFIG_LIBDIR", joined(dirs, separator)}};
}

std::map<std::string, std::string> dependency_default_options(const fs::path& python) {
  std::map<std::string, std::string> options = {
      {"BUILD_SHARED_LIBS", "OFF"},
      {"BUILD_TESTING", "OFF"},
      {"CMAKE_INSTALL_LIBDIR", "lib"},
      {"CMAKE_POLICY_VERSION_MINIMUM", "3.5"},
      {"CPM_USE_LOCAL_PACKAGES", "ON"},
      {"FETCHCONTENT_FULLY_DISCONNECTED", "ON"},
  };
  if (!python.empty()) {
    for (const char* name : {"Python3_EXECUTABLE", "Python_EXECUTABLE", "PYTHON_EXECUTABLE"}) {
      options[name] = path_text(python);
    }
  }
  return options;
}

std::map<std::string, std::string> offline_environment(const fs::path& home) {
  constexpr std::string_view dead_proxy = "http://127.0.0.1:9";
  std::map<std::string, std::string> env;
  for (const char* name : {"HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY"}) {
    env[name] = dead_proxy;
    env[lower(name)] = dead_proxy;
  }
  env["GIT_ALLOW_PROTOCOL"] = "file";
  env["GIT_CEILING_DIRECTORIES"] = home.string();
  return env;
}

} // namespace mud
