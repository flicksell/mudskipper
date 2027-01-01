// The decisions of the discovery loop: what one pass does with a request log, cycles, and
// recorded resolutions (interception.md, "The discovery loop").
#include "deps/plan.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "intercept/system_pkgconfig.hpp"
#include "nlohmann/json.hpp"
#include "util/distribution.hpp"
#include "util/signs.hpp"
#include "util/text.hpp"

namespace mud::deps {
namespace {

std::string ticked(std::string_view name) { return "`" + std::string(name) + "`"; }

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

bool answered(Request::Answer answer) {
  return answer == Request::Answer::store || answer == Request::Answer::system ||
         answer == Request::Answer::tool || answer == Request::Answer::library ||
         answer == Request::Answer::machine;
}

std::string describe(const Request& request) {
  if (request.kind == Request::Kind::fetch_content) {
    return "fetches " + ticked(request.name) + (request.url.empty() ? "" : " from " + request.url);
  }
  return "requires the CMake package " + ticked(request.name);
}

Error unmapped_error(std::string_view self, const Lookup& lookup) {
  const Request& request = lookup.request;
  if (!lookup.shared.empty()) {
    return shared_url_error(self, request, lookup.shared);
  }
  std::string help;
  if (request.kind == Request::Kind::fetch_content) {
    const std::string url = request.url.empty() ? "<url>" : request.url;
    help = "declare it in [dependencies] (" + lower(request.name) + " = { git = \"" + url +
           "\" }), switch the feature off with `options`, or pin it for " + ticked(self) +
           " with `vendor`";
  } else {
    help = "declare it in [dependencies] with its source and find = [\"" + request.name +
           "\"], or switch the feature off with `options`";
  }
  return Error{ticked(self) + " " + describe(request) +
                   ", which is neither a dependency nor in the index",
               help, exit_failure, /*index_lacks=*/true};
}

Error rejected_error(std::string_view self, const Lookup& lookup, const std::string& why) {
  const Request& request = lookup.request;
  std::string what = ticked(request.name);
  if (!request.version.empty()) {
    what += " version " + request.version;
  }
  for (std::size_t i = 0; i < request.components.size(); ++i) {
    what += (i == 0 ? " with components " : ", ") + request.components[i];
  }
  const std::string copy = lookup.package ? "the built " + ticked(*lookup.package)
                                          : "the store's copy";
  return Error{ticked(self) + " requires " + what + ", which " + copy + " does not satisfy" +
                   (why.empty() ? "" : ": " + why),
               "mud builds one version of each package; switch the feature off with `options` "
               "if it needs another version or components it lacks",
               exit_failure};
}

const char* answer_text(Request::Answer answer) {
  switch (answer) {
  case Request::Answer::store: return "store";
  case Request::Answer::store_rejected: return "store-rejected";
  case Request::Answer::system: return "system";
  case Request::Answer::tool: return "tool";
  case Request::Answer::library: return "library";
  case Request::Answer::machine: return "machine";
  case Request::Answer::not_found: break;
  }
  return "not-found";
}

std::optional<Request::Answer> answer_from(std::string_view text) {
  for (Request::Answer answer :
       {Request::Answer::store, Request::Answer::store_rejected, Request::Answer::system,
        Request::Answer::tool, Request::Answer::not_found, Request::Answer::library,
        Request::Answer::machine}) {
    if (text == answer_text(answer)) {
      return answer;
    }
  }
  return std::nullopt;
}

// The text of the `CMake Error` messages in a configure's stderr, in lower case: each from its
// first line to the next warning. Empty when there is none.
std::string cmake_errors(std::string_view err) {
  std::string out;
  bool in_error = false;
  std::size_t start = 0;
  while (start < err.size()) {
    std::size_t end = err.find('\n', start);
    if (end == std::string_view::npos) {
      end = err.size();
    }
    const std::string_view line = err.substr(start, end - start);
    if (line.starts_with(signs::cmake_error)) {
      in_error = true;
    } else if (line.starts_with("CMake Warning") || line.starts_with("CMake Deprecation Warning")) {
      in_error = false;
    }
    if (in_error) {
      out += lower(line);
      out += '\n';
    }
    start = end + 1;
  }
  return out;
}

// Whether the errors name the lookup: its name as written or the package it maps to.
bool names_lookup(const std::string& errors, const Lookup& lookup) {
  return errors.find(lower(lookup.request.name)) != std::string::npos ||
         (lookup.package && errors.find(lower(*lookup.package)) != std::string::npos);
}

} // namespace

Error shared_url_error(std::string_view self, const Request& request,
                       const std::vector<UrlClaim>& shared) {
  std::string packages;
  std::string tags;
  for (std::size_t i = 0; i < shared.size(); ++i) {
    const std::string separator = i == 0 ? "" : i + 1 == shared.size() ? " and " : ", ";
    packages += separator + ticked(shared[i].package);
    tags += separator + ticked(shared[i].ref_prefix) + " for " + ticked(shared[i].package);
  }
  const std::string ref = request.ref.empty() ? "" : " at " + ticked(request.ref);
  return Error{ticked(self) + " fetches " + ticked(request.name) + " from " + request.url + ref +
                   ", a repository that index packages " + packages +
                   " share; neither its GIT_TAG nor its name says which it means",
               "a GIT_TAG that starts as one package's tags do (" + tags +
                   "), or a commit under one package's name, says which; or pin it for " +
                   ticked(self) + " with `vendor`",
               exit_failure};
}

std::optional<std::string> package_for(const Request& request, std::string_view url_key,
                                       const NameMap& map) {
  if (request.kind == Request::Kind::fetch_content && !url_key.empty()) {
    // Never by name alone: that could substitute a different project.
    return map.package_for_url(url_key, request.ref, request.name);
  }
  return map.package_for_find(request.name, request.names);
}

std::vector<MissingPart> missing_parts(const std::vector<const Request*>& requests, std::size_t at,
                                       const NameMap& map) {
  const Request& outer = *requests[at];
  std::vector<MissingPart> parts;
  if (outer.kind != Request::Kind::find_package || outer.found ||
      outer.answer != Request::Answer::store_rejected) {
    return parts;
  }
  const std::optional<std::string> own = map.package_for_find(outer.name, outer.names);
  const auto part = [&](const std::string& name) -> std::optional<MissingPart> {
    const auto package = map.package_for_find(name);
    if (!package || package == own) {
      return std::nullopt;
    }
    return MissingPart{name, *package};
  };
  const auto add = [](std::vector<MissingPart>& to, const MissingPart& item) {
    if (std::none_of(to.begin(), to.end(),
                     [&](const MissingPart& p) { return p.package == item.package; })) {
      to.push_back(item);
    }
  };
  std::set<std::string> refused; // lower case
  for (std::size_t i = at + 1; i < requests.size() && requests[i]->depth > outer.depth; ++i) {
    const Request& nested = *requests[i];
    if (nested.kind != Request::Kind::find_package ||
        nested.answer != Request::Answer::not_found) {
      continue;
    }
    if (const auto found = part(nested.name)) {
      refused.insert(lower(nested.name));
      add(parts, *found);
    }
  }
  // The config file stops at the first component it lacks (Qt's), or looks for all of them.
  // Its parts are named after the package that answered: Qt6Core for QT NAMES Qt6 Qt5.
  std::string stem = outer.name;
  for (const std::string& name : outer.names) {
    if (own && !map.package_for_find(stem)) {
      stem = name;
    }
  }
  const auto named = [&](const std::string& component) { return stem + component; };
  if (std::any_of(outer.components.begin(), outer.components.end(), [&](const std::string& c) {
        return refused.contains(lower(named(c)));
      })) {
    parts.clear();
    for (const std::string& component : outer.components) {
      // Not one the store answered.
      const bool answered = std::any_of(
          requests.begin() + static_cast<std::ptrdiff_t>(at), requests.end(), [&](const Request* r) {
            return r->found && lower(r->name) == lower(named(component));
          });
      if (const auto found = part(named(component)); found && !answered) {
        add(parts, *found);
      }
    }
  }
  return parts;
}

bool needs_python(const Request& request) {
  return request.kind == Request::Kind::find_package &&
         request.answer == Request::Answer::not_found &&
         (request.name == "Python3" || request.name == "Python" ||
          request.name == "PythonInterp") &&
         std::ranges::none_of(request.components, [](const std::string& component) {
           return component.starts_with("Development"); // which an interpreter alone does not bring
         });
}

Result<PassDecision> decide_pass(const PassInput& input) {
  PassDecision decision;
  std::set<std::string> added;
  std::set<std::string> not_found;
  std::set<std::string> own_lookups;
  bool required_failed = false;
  const auto in_stack = [&](const std::string& package) {
    return std::find(input.stack.begin(), input.stack.end(), package) != input.stack.end();
  };

  std::vector<const Request*> requests;
  for (const Lookup& lookup : input.lookups) {
    requests.push_back(&lookup.request);
  }
  for (std::size_t at = 0; at < input.lookups.size(); ++at) {
    const Lookup& lookup = input.lookups[at];
    const Request& request = lookup.request;
    RecordedLookup record{request.kind == Request::Kind::fetch_content,
                          request.name,
                          lookup.url_key,
                          request.required,
                          request.answer,
                          lookup.package,
                          "refused",
                          request.names};
    if (request.required && !request.found) {
      required_failed = true;
    }
    if (request.answer == Request::Answer::system && request.required && !request.found &&
        !decision.missing_system) {
      decision.missing_system = request.name;
    }
    if (request.answer == Request::Answer::library && request.found &&
        request.kind == Request::Kind::find_package) {
      own_lookups.insert(request.name);
    }
    if (request.answer == Request::Answer::tool && request.required && !request.found &&
        input.configure_failed && !decision.missing_tool) {
      decision.missing_tool = request.name;
    }
    if (answered(request.answer)) {
      record.decision = "answered";
      decision.record.push_back(std::move(record));
      continue;
    }
    if (request.answer == Request::Answer::store_rejected) {
      if (request.required) {
        // It lacks parts that other packages provide: those are what is required.
        bool progress = false;
        for (const MissingPart& part : missing_parts(requests, at, input.names)) {
          if (part.package == input.self || in_stack(part.package) ||
              input.deps.contains(part.package)) {
            continue;
          }
          progress = true;
          if (added.insert(part.package).second) {
            decision.added.push_back(Addition{part.package, part.name, false, false});
          }
          decision.record.push_back(RecordedLookup{false, part.name, "", true,
                                                   Request::Answer::not_found, part.package,
                                                   "added"});
        }
        if (progress) {
          continue;
        }
        return std::unexpected(
            rejected_error(input.self, lookup, not_found_chain(requests, at)));
      }
      not_found.insert(request.name);
      decision.record.push_back(std::move(record));
      continue;
    }
    const std::optional<std::string>& package = lookup.package;
    if (package && (*package == input.self || input.deps.contains(*package) ||
                    added.contains(*package))) {
      record.decision = "skipped";
      decision.record.push_back(std::move(record));
      continue;
    }
    if (request.required) {
      if (!package && needs_python(request)) {
        if (!decision.missing_tool) {
          decision.missing_tool = request.name;
        }
        decision.record.push_back(std::move(record));
        continue;
      }
      if (!package) {
        return std::unexpected(unmapped_error(input.self, lookup));
      }
      if (in_stack(*package)) {
        std::string cycle;
        for (auto it = std::find(input.stack.begin(), input.stack.end(), *package);
             it != input.stack.end(); ++it) {
          cycle += ticked(*it) + " -> ";
        }
        cycle += ticked(input.self) + " -> " + ticked(*package);
        return fail("dependency cycle: " + cycle,
                    "switch the lookup of " + ticked(request.name) + " in " +
                        ticked(input.self) + " off with `options`");
      }
    } else if (!package || !input.roots.contains(*package)) {
      not_found.insert(request.name);
      decision.record.push_back(std::move(record));
      continue;
    } else if (in_stack(*package)) {
      not_found.insert(request.name);
      decision.cut = true;
      decision.warnings.push_back(ticked(input.self) + " is built without " + ticked(*package) +
                                  ", which it looks up as " + ticked(request.name) +
                                  ": the two depend on each other");
      decision.record.push_back(std::move(record));
      continue;
    }
    added.insert(*package);
    decision.added.push_back(
        Addition{*package, request.name, request.kind == Request::Kind::fetch_content, false});
    record.decision = "added";
    decision.record.push_back(std::move(record));
  }

  if (input.configure_failed && decision.added.empty()) {
    if (!required_failed) {
      // A configure that stops with an error of its own names what it missed. An error that
      // names no refused lookup is not one a dependency fixes, and is shown as it is.
      const std::string errors = cmake_errors(input.configure_errors);
      for (std::size_t i = input.lookups.size(); i-- > 0;) {
        const Lookup& lookup = input.lookups[i];
        const Request& request = lookup.request;
        if (request.required || request.answer != Request::Answer::not_found ||
            !lookup.package || *lookup.package == input.self ||
            input.deps.contains(*lookup.package) || in_stack(*lookup.package) ||
            (!errors.empty() && !names_lookup(errors, lookup))) {
          continue;
        }
        decision.added.push_back(Addition{*lookup.package, request.name,
                                          request.kind == Request::Kind::fetch_content, true});
        decision.record[i].decision = "promoted";
        decision.warnings.push_back(
            "guessing that " + ticked(input.self) + " needs " + ticked(*lookup.package) +
            ": its configure failed after an optional lookup of " + ticked(request.name));
        break;
      }
    }
    decision.configure_error = decision.added.empty();
  }

  for (const Addition& addition : decision.added) {
    if (addition.promoted) {
      not_found.erase(addition.lookup);
    }
  }
  decision.optional_not_found.assign(not_found.begin(), not_found.end());
  decision.own_lookups.assign(own_lookups.begin(), own_lookups.end());
  return decision;
}

std::vector<std::string>
not_offered_warnings(const std::map<std::string, std::vector<RecordedLookup>>& lookups,
                     const std::set<std::string>& graph, const std::set<std::string>& roots) {
  std::vector<std::string> warnings;
  for (const auto& [self, records] : lookups) {
    std::set<std::string> warned;
    for (const RecordedLookup& record : records) {
      if (record.required || record.decision != "refused" || !record.package ||
          *record.package == self || roots.contains(*record.package) ||
          !graph.contains(*record.package) || !warned.insert(*record.package).second) {
        continue;
      }
      const std::string& package = *record.package;
      warnings.push_back(ticked(self) + " looked for " + ticked(record.name) +
                         " and was not given " + ticked(package) +
                         ", which is built only because another package requires it; add " +
                         ticked(package) + " to [dependencies] to build " + ticked(self) +
                         " with it");
    }
  }
  return warnings;
}

bool resolution_valid(const Resolution& resolution, const NameMap& map,
                      const std::set<std::string>& roots) {
  // Packages of the set that a required lookup or a promotion accounts for: those are in it
  // whatever the root names are.
  std::set<std::string> needed;
  for (const RecordedLookup& lookup : resolution.lookups) {
    if (lookup.package && (lookup.required || lookup.decision == "promoted")) {
      needed.insert(*lookup.package);
    }
  }
  for (const RecordedLookup& lookup : resolution.lookups) {
    if (!lookup.required && lookup.answer == Request::Answer::store && lookup.package &&
        !roots.contains(*lookup.package) && !needed.contains(*lookup.package) &&
        std::find(resolution.deps.begin(), resolution.deps.end(), *lookup.package) !=
            resolution.deps.end()) {
      return false; // offered to an optional lookup only because it was a root name then
    }
  }
  for (const RecordedLookup& lookup : resolution.lookups) {
    if (lookup.answer == Request::Answer::tool) {
      continue;
    }
    Request request;
    request.kind = lookup.fetch_content ? Request::Kind::fetch_content
                                        : Request::Kind::find_package;
    request.name = lookup.name;
    request.names = lookup.names;
    // A name the machine or the library itself answered counts too: one that means a package only
    // now is the store's to answer.
    if (package_for(request, lookup.url_key, map) != lookup.package) {
      return false;
    }
    if (lookup.required || lookup.answer != Request::Answer::not_found || !lookup.package) {
      continue;
    }
    const bool root = roots.contains(*lookup.package);
    if ((lookup.decision == "refused" && root) || (lookup.decision == "added" && !root)) {
      return false;
    }
  }
  return true;
}

namespace {

struct SystemPackageNames {
  std::string_view cmake_name;
  PackageNames packages;
};

// The development package that provides each Linux system-allowlist name.
constexpr SystemPackageNames system_package_names[] = {
    {"X11", {"libx11-dev", "libX11-devel", "libX11-devel", "libx11", "libx11-dev"}},
    {"Wayland", {"libwayland-dev", "wayland-devel", "wayland-devel", "wayland", "wayland-dev"}},
    {"ALSA", {"libasound2-dev", "alsa-lib-devel", "alsa-devel", "alsa-lib", "alsa-lib-dev"}},
    {"PulseAudio",
     {"libpulse-dev", "pulseaudio-libs-devel", "libpulse-devel", "libpulse", "pulseaudio-dev"}},
    {"PipeWire",
     {"libpipewire-0.3-dev", "pipewire-devel", "pipewire-devel", "libpipewire", "pipewire-dev"}},
    {"EGL", {"libegl-dev", "libglvnd-devel", "libglvnd-devel", "libglvnd", "mesa-dev"}},
    {"GLX", {"libglx-dev", "libglvnd-devel", "libglvnd-devel", "libglvnd", "mesa-dev"}},
    {"udev", {"libudev-dev", "systemd-devel", "systemd-devel", "systemd-libs", "eudev-dev"}},
    {"DBus1", {"libdbus-1-dev", "dbus-devel", "dbus-1-devel", "dbus", "dbus-dev"}},
    {"xkbcommon",
     {"libxkbcommon-dev", "libxkbcommon-devel", "libxkbcommon-devel", "libxkbcommon",
      "libxkbcommon-dev"}},
    {"OpenGL", {"libgl-dev", "mesa-libGL-devel", "Mesa-libGL-devel", "mesa", "mesa-dev"}},
    {"Vulkan",
     {"libvulkan-dev", "vulkan-loader-devel", "vulkan-devel", "vulkan-icd-loader",
      "vulkan-loader-dev"}},
    {"UUID",
     {"uuid-dev", "libuuid-devel", "libuuid-devel", "util-linux-libs", "util-linux-dev"}},
};

} // namespace

std::string system_install_help(std::string_view cmake_name, std::string_view os_release) {
#ifndef __linux__
  // The loader comes with the Vulkan SDK there (MoltenVK on macOS), which sets VULKAN_SDK.
  if (cmake_name == "Vulkan") {
    return "install the Vulkan SDK (https://vulkan.lunarg.com), which sets VULKAN_SDK; for the "
           "headers alone, `mud add vulkan-headers`";
  }
#endif
  const Distribution distribution = distribution_of(os_release);
  for (const SystemPackageNames& package : system_package_names) {
    if (!std::ranges::equal(package.cmake_name, cmake_name, [](char a, char b) {
          return std::tolower(static_cast<unsigned char>(a)) ==
                 std::tolower(static_cast<unsigned char>(b));
        })) {
      continue;
    }
    const PackageNames& names = package.packages;
    if (distribution != Distribution::other) {
      return install_command(distribution, name_in(names, distribution));
    }
    return "install " + std::string(names.debian) + " (Debian, Ubuntu), " +
           std::string(names.fedora) + " (Fedora) or " + std::string(names.arch) +
           " (Arch) with your distribution's package manager";
  }
  return "install the development package that provides " + ticked(cmake_name) +
         " with your system's package manager, or switch the feature off with `options`";
}

bool uses_python(const std::vector<Request>& requests, std::string_view cache_text,
                 std::string_view build_ninja, const std::filesystem::path& python) {
  if (std::ranges::any_of(requests, [](const Request& request) {
        return request.kind == Request::Kind::find_package && request.name.starts_with("Python");
      })) {
    return true;
  }
  if (python.empty()) {
    return false;
  }
  const std::string path = python.generic_string();
  for (std::string_view line : lines_of(cache_text)) {
    const std::size_t colon = line.find(':');
    const std::size_t equals = line.find('=', colon == std::string_view::npos ? 0 : colon);
    if (colon == std::string_view::npos || equals == std::string_view::npos) {
      continue;
    }
    std::string value(line.substr(equals + 1));
    std::ranges::replace(value, '\\', '/');
    if (value == path && std::ranges::find(python_variables, line.substr(0, colon)) ==
                             std::ranges::end(python_variables)) {
      return true;
    }
  }
  // As Ninja's file writes a path: `C$:\Python\python.exe`, with `$ ` for a blank.
  std::string text;
  text.reserve(build_ninja.size());
  for (std::size_t i = 0; i < build_ninja.size(); ++i) {
    const char c = build_ninja[i];
    if (c == '$' && i + 1 < build_ninja.size() &&
        (build_ninja[i + 1] == ':' || build_ninja[i + 1] == ' ')) {
      continue;
    }
    text += c == '\\' ? '/' : c;
  }
  return text.find(path) != std::string::npos;
}

std::vector<std::string> platform_lacks(const std::vector<MissingFind>& missing,
                                        std::string_view cache_text,
                                        const std::vector<std::string>& platform) {
  std::set<std::string> lacks;
  for (const MissingFind& find : missing) {
    const std::size_t entry = cache_text.find("\n" + find.variable + ":");
    if (entry != std::string_view::npos) {
      std::string_view line = cache_text.substr(entry + 1);
      line = line.substr(0, line.find_first_of("\r\n"));
      if (!line.ends_with("-NOTFOUND") && !line.ends_with("=")) {
        continue;
      }
    }
    const auto name = std::ranges::find_if(
        find.names, [](const std::string& word) { return !system_package_of(word).empty(); });
    if (find.kind == "library" && name != find.names.end() &&
        std::ranges::none_of(find.names, [&](const std::string& word) {
          return std::ranges::find(platform, word) != platform.end();
        })) {
      lacks.insert(*name);
    }
  }
  return {lacks.begin(), lacks.end()};
}

std::string platform_lacks_text(const std::vector<std::string>& libraries) {
  constexpr std::size_t shown = 6;
  std::string text;
  for (std::size_t i = 0; i < std::min(shown, libraries.size()); ++i) {
    text += (i == 0 ? "" : ", ") + ticked(libraries[i]);
  }
  if (libraries.size() > shown) {
    text += " and " + std::to_string(libraries.size() - shown) + " more";
  }
  return text;
}

std::string platform_lacks_help(const std::vector<std::string>& libraries,
                                std::string_view os_release) {
  if (libraries.empty()) return {};
  std::string name = libraries.front();
  std::ranges::transform(name, name.begin(), [](char c) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  });
  std::string example;
  switch (distribution_of(os_release)) {
  case Distribution::debian: example = " (named like `lib" + name + "-dev`)"; break;
  case Distribution::fedora: example = " (`sudo dnf install 'pkgconfig(" + name + ")'`)"; break;
  case Distribution::amazon2: example = " (`sudo yum install 'pkgconfig(" + name + ")'`)"; break;
  case Distribution::suse: example = " (`sudo zypper install 'pkgconfig(" + name + ")'`)"; break;
  case Distribution::alpine: example = " (named like `lib" + name + "-dev`)"; break;
  case Distribution::arch:
  case Distribution::other: break;
  }
  return "install the development packages of those it needs" + example +
         ", and mud builds it again with them";
}

std::string resolutions_json(const std::vector<Resolution>& resolutions) {
  nlohmann::json out = nlohmann::json::array();
  for (const Resolution& resolution : resolutions) {
    nlohmann::json lookups = nlohmann::json::array();
    for (const RecordedLookup& lookup : resolution.lookups) {
      nlohmann::json item = {
          {"kind", lookup.fetch_content ? "FetchContent" : "find_package"},
          {"name", lookup.name},
          {"url", lookup.url_key},
          {"required", lookup.required},
          {"answer", answer_text(lookup.answer)},
          {"package", lookup.package ? nlohmann::json(*lookup.package) : nlohmann::json()},
          {"decision", lookup.decision},
      };
      if (!lookup.names.empty()) {
        item["names"] = lookup.names;
      }
      lookups.push_back(std::move(item));
    }
    nlohmann::json populated = nlohmann::json::array();
    for (const Populated& content : resolution.populated) {
      populated.push_back({{"name", content.name},
                           {"url", content.url},
                           {"git", content.git},
                           {"ref", content.ref},
                           {"hash", content.hash},
                           {"where", content.where}});
    }
    out.push_back({{"deps", resolution.deps},
                   {"lookups", std::move(lookups)},
                   {"populated", std::move(populated)},
                   {"trimmed", resolution.trimmed},
                   {"machine", resolution.machine}});
    if (!resolution.host_programs.empty()) {
      out.back()["host_programs"] = resolution.host_programs;
    }
  }
  return out.dump(1) + "\n";
}

std::vector<Resolution> parse_resolutions(std::string_view json_text) {
  const nlohmann::json json = nlohmann::json::parse(json_text, nullptr, false);
  if (!json.is_array()) {
    return {};
  }
  std::vector<Resolution> resolutions;
  try {
    for (const nlohmann::json& item : json) {
      Resolution resolution;
      resolution.deps = item.at("deps").get<std::vector<std::string>>();
      if (item.contains("trimmed")) {
        resolution.trimmed = item.at("trimmed").get<std::map<std::string, std::string>>();
      }
      resolution.machine = item.at("machine").get<std::vector<std::string>>();
      resolution.host_programs = item.value("host_programs", std::vector<std::string>{});
      // Absent from a record of an older mud, whose populated packages are then unknown.
      for (const nlohmann::json& content : item.value("populated", nlohmann::json::array())) {
        resolution.populated.push_back(
            Populated{content.at("name").get<std::string>(), content.at("url").get<std::string>(),
                      content.at("git").get<bool>(), content.at("ref").get<std::string>(),
                      content.at("hash").get<std::string>(),
                      content.at("where").get<std::string>()});
      }
      for (const nlohmann::json& entry : item.at("lookups")) {
        RecordedLookup lookup;
        const std::string kind = entry.at("kind").get<std::string>();
        if (kind != "FetchContent" && kind != "find_package") {
          return {};
        }
        lookup.fetch_content = kind == "FetchContent";
        lookup.name = entry.at("name").get<std::string>();
        lookup.url_key = entry.at("url").get<std::string>();
        lookup.required = entry.at("required").get<bool>();
        const auto answer = answer_from(entry.at("answer").get<std::string>());
        if (!answer) {
          return {};
        }
        lookup.answer = *answer;
        if (!entry.at("package").is_null()) {
          lookup.package = entry.at("package").get<std::string>();
        }
        lookup.decision = entry.at("decision").get<std::string>();
        lookup.names = entry.value("names", std::vector<std::string>{});
        resolution.lookups.push_back(std::move(lookup));
      }
      resolutions.push_back(std::move(resolution));
    }
  } catch (const nlohmann::json::exception&) {
    return {};
  }
  return resolutions;
}

void add_resolution(std::vector<Resolution>& resolutions, Resolution resolution) {
  std::sort(resolution.deps.begin(), resolution.deps.end());
  // The same lookup decided the same way in several passes is kept once.
  std::vector<RecordedLookup> unique;
  for (RecordedLookup& lookup : resolution.lookups) {
    if (std::find(unique.begin(), unique.end(), lookup) == unique.end()) {
      unique.push_back(std::move(lookup));
    }
  }
  resolution.lookups = std::move(unique);
  const auto same = std::find_if(resolutions.begin(), resolutions.end(),
                                 [&](const Resolution& r) { return r.deps == resolution.deps; });
  if (same != resolutions.end()) {
    *same = std::move(resolution);
  } else {
    resolutions.push_back(std::move(resolution));
  }
}

} // namespace mud::deps
