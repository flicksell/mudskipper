#include "deps/unbuilt.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <system_error>
#include <utility>

#include "deps/plan.hpp"
#include "intercept/intercept.hpp"
#include "spec/spec.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::vector<std::string> split(std::string_view text, char by) {
  std::vector<std::string> out;
  for (std::size_t start = 0; start <= text.size();) {
    const std::size_t end = std::min(text.find(by, start), text.size());
    if (end > start) out.emplace_back(text.substr(start, end - start));
    start = end + 1;
  }
  return out;
}

// "`a`, `b` and `c`"; of many the first few.
std::string listed(const std::vector<std::string>& names) {
  constexpr std::size_t most = 12;
  std::string out;
  if (names.size() > most) {
    for (std::size_t i = 0; i < most; ++i) out += ticked(names[i]) + ", ";
    return out + "and " + std::to_string(names.size() - most) + " more";
  }
  for (std::size_t i = 0; i < names.size(); ++i) {
    out += (i == 0 ? "" : i + 1 == names.size() ? " and " : ", ") + ticked(names[i]);
  }
  return out;
}

void add(std::vector<std::string>& names, std::string name) {
  if (!name.empty() && std::ranges::find(names, name) == names.end()) {
    names.push_back(std::move(name));
  }
}

// The pkg-config modules to ask for the index's library `entry`: those its targets are named after
// (`ffmpeg::libavcodec`, of a package that mud makes from .pc files), else the one with its name.
std::vector<std::string> modules_of(const IndexEntry& entry, const std::vector<Installs>& installs) {
  std::set<std::string> modules;
  for (const Installs& row : installs) {
    if (row.package == entry.name) modules.insert(row.modules.begin(), row.modules.end());
  }
  std::vector<std::string> named;
  for (const std::string& target : entry.settings.targets) {
    if (const std::string prefix = entry.name + "::";
        target.starts_with(prefix) && modules.contains(target.substr(prefix.size()))) {
      named.push_back(target.substr(prefix.size()));
    }
  }
  if (!named.empty()) return named;
  for (const std::string& name : {entry.name, "lib" + entry.name}) {
    if (modules.contains(name)) return {name};
  }
  return modules.size() == 1 ? std::vector<std::string>(modules.begin(), modules.end())
                             : std::vector<std::string>();
}

// What installs a library that people take from their machine, by its CMake package, pkg-config
// module or name, in lower case. Those of the platform are in deps::system_install_help.
struct LibraryPackage {
  std::string_view name;
  PackageNames packages;
  std::string_view brew;
};
constexpr LibraryPackage library_packages[] = {
    {"openssl",
     {"libssl-dev", "openssl-devel", "libopenssl-devel", "openssl", "openssl-dev"},
     "openssl"},
    {"zlib", {"zlib1g-dev", "zlib-devel", "zlib-devel", "zlib", "zlib-dev"}, "zlib"},
    {"curl",
     {"libcurl4-openssl-dev", "libcurl-devel", "libcurl-devel", "curl", "curl-dev"},
     "curl"},
    {"sqlite3",
     {"libsqlite3-dev", "sqlite-devel", "sqlite3-devel", "sqlite", "sqlite-dev"},
     "sqlite"},
    {"sdl2", {"libsdl2-dev", "SDL2-devel", "SDL2-devel", "sdl2", "sdl2-dev"}, "sdl2"},
    {"sdl3", {"libsdl3-dev", "SDL3-devel", "SDL3-devel", "sdl3", "sdl3-dev"}, "sdl3"},
    {"gtk4", {"libgtk-4-dev", "gtk4-devel", "gtk4-devel", "gtk4", "gtk4.0-dev"}, "gtk4"},
    {"gtk+-3.0", {"libgtk-3-dev", "gtk3-devel", "gtk3-devel", "gtk3", "gtk+3.0-dev"}, "gtk+3"},
    {"qt6",
     {"qt6-base-dev", "qt6-qtbase-devel", "qt6-base-devel", "qt6-base", "qt6-qtbase-dev"},
     "qt"},
};

// How to install the library that is looked up as one of `names`, of which `modules` are pkg-config's.
std::string install_help(const std::vector<std::string>& names,
                         const std::vector<std::string>& modules, Os os,
                         std::string_view os_release) {
  const Distribution distribution = distribution_of(os_release);
  for (const std::string& name : names) {
    for (const std::string& allowed : system_allowlist(os)) {
      if (lowered(allowed) == lowered(name)) return deps::system_install_help(name, os_release);
    }
    for (const LibraryPackage& known : library_packages) {
      if (known.name != lowered(name)) continue;
      if (os == Os::macos) return "brew install " + std::string(known.brew);
      if (os == Os::linux_os && distribution != Distribution::other) {
        return install_command(distribution, name_in(known.packages, distribution));
      }
    }
  }
  if (os == Os::linux_os) {
    // Their packages say which modules they hold.
    if (!modules.empty() &&
        (distribution == Distribution::fedora || distribution == Distribution::suse)) {
      std::string wanted;
      for (const std::string& module : modules) {
        wanted += (wanted.empty() ? "'" : " '") + ("pkgconfig(" + module + ")'");
      }
      return install_command(distribution, wanted);
    }
    return "install its development package with your system's package manager";
  }
  return "install it";
}

} // namespace

std::string version_to_build(const Index& index, std::string_view name, std::string_view system) {
  const IndexEntry* entry = index.newest(name);
  if (entry == nullptr || (!entry->systems.empty() &&
                           std::ranges::find(entry->systems, system) == entry->systems.end())) {
    return {};
  }
  return entry->version;
}

std::string build_instead(std::string_view name) {
  return ticked(std::string(names::tool) + " add " + std::string(name));
}

std::string how_to_find_help(std::string_view name) {
  return "say how it is found: its CMake package with `find = [\"...\"]`, its pkg-config module with "
         "`pkg-config = [\"...\"]`, or its name with `libs = [\"" + std::string(name) +
         "\"]`; for files, give their folder as `path` in place of `from-machine`";
}

Result<UnbuiltLink> plan_unbuilt(const Unbuilt& library, const Index& index,
                                 const std::vector<Installs>& installs) {
  UnbuiltLink out;
  out.name = library.name;
  out.dev = library.dev;
  if (!library.path.empty()) {
    out.include = library.include.value_or(std::vector<std::string>());
    out.files = library.libs;
    return out;
  }
  out.finds = library.find;
  out.components = library.components;
  out.targets = library.targets;
  out.find_variables = library.find_variables;
  out.modules = library.pkg_config;
  out.libraries = library.libs;
  const IndexEntry* entry = index.find(library.name);
  if (entry != nullptr) {
    out.known = entry->settings.targets;
  }
  if (!out.finds.empty() || !out.modules.empty() || !out.libraries.empty()) {
    return out;
  }
  if (entry == nullptr) {
    return fail(ticked(library.name) + " is to come from this machine, and the index does not know how "
                                       "it is found",
                how_to_find_help(library.name), exit_usage);
  }
  for (const std::string& name : entry->settings.find) add(out.finds, name);
  // Its own name too, as packages write it: a file system tells `SDL3Config.cmake` from
  // `sdl3Config.cmake`, and the index does not say which it is.
  std::string upper = library.name;
  for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  std::string capital = library.name;
  capital[0] = upper[0];
  for (const std::string& name : {library.name, upper, capital}) add(out.finds, name);
  out.modules = modules_of(*entry, installs);
  return out;
}

Result<std::vector<UnbuiltLink>> unbuilt_links(const Manifest& manifest, const fs::path& project_root,
                                               ProfileName profile) {
  std::vector<UnbuiltLink> links;
  if (manifest.unbuilt.empty()) return links;
  auto index = load_index();
  if (!index) return std::unexpected(index.error());
  const std::vector<Installs> installs = load_installs();
  for (const Unbuilt& library : manifest.unbuilt) {
    if (!library.used_here()) continue;
    auto link = plan_unbuilt(library, *index, installs);
    if (!link) return std::unexpected(link.error());
    if (!library.path.empty()) {
      const auto [text, unset] = expand_env_path(library.path);
      if (!unset.empty()) {
        return fail("the folder of " + ticked(library.name) + " is " + ticked(library.path) + ", and " +
                        unset + " is not set",
                    "set " + unset + " to the folder where it is on this machine");
      }
      link->folder = (project_root / fs::path(text)).lexically_normal();
      std::error_code error;
      if (!fs::is_directory(link->folder, error)) {
        return fail("the folder of " + ticked(library.name) + " does not exist: " +
                        ticked(link->folder.generic_string()),
                    library.path == text ? "`path` is relative to the folder of mud.toml"
                                         : "that is what " + ticked(library.path) + " says here");
      }
      if (profile == ProfileName::dev && library.debug_libs) link->files = *library.debug_libs;
      if (!library.include && fs::is_directory(link->folder / "include", error)) {
        link->include = {"include"};
      }
      for (const auto* paths : {&link->include, &link->files}) {
        for (const std::string& path : *paths) {
          if (!fs::exists(link->folder / fs::path(path), error)) {
            return fail(ticked(library.name) + " has no " + ticked(path) + " in " +
                            ticked(link->folder.generic_string()),
                        "`libs`, `debug-libs` and `include` are relative to `path`, and can differ "
                        "by system: [dependencies." + library.name + "." +
                            std::string(target_system()) + "]");
          }
        }
      }
    }
    links.push_back(std::move(*link));
  }
  return links;
}

Result<void> check_one_source(const std::vector<UnbuiltLink>& libraries,
                              const std::vector<ResolvedPackage>& packages) {
  std::error_code error;
  for (const UnbuiltLink& library : libraries) {
    for (const ResolvedPackage& package : packages) {
      std::string shared; // the name by which both are known
      std::vector<std::string> names = package.settings.find;
      names.push_back(package.name);
      for (const std::string& find : library.finds) {
        if (std::ranges::any_of(names, [&](const std::string& name) {
              return lowered(name) == lowered(find);
            })) {
          shared = find;
        }
      }
      for (const std::string& folder : package.meta.pkgconfig_dirs) {
        for (const std::string& module : library.modules) {
          if (fs::exists(package.prefix / folder / (module + ".pc"), error)) {
            shared = module;
          }
        }
      }
      for (const std::string& name : library.libraries) {
        for (const char* folder : {"lib", "lib64"}) {
          if (package.prefix.empty()) break; // built with the project: no file of it is there yet
          for (const std::string& file : {"lib" + name + ".a", "lib" + name + ".so",
                                          "lib" + name + ".dylib", name + ".lib"}) {
            if (fs::exists(package.prefix / folder / file, error)) shared = name;
          }
        }
      }
      if (shared.empty()) continue;
      return fail(ticked(library.name) + " is " + ticked(shared) + " of this machine, and this build has " +
                      ticked(shared) + " of the " + ticked(package.name) + " that " +
                      std::string(names::tool) + " builds",
                  "a program has one copy of a library: remove the entry " + ticked(library.name) +
                      " and " + build_instead(package.name) + ", or take what needs " + package.name +
                      " from this machine too (`mud tree --why " + package.name + "`)",
                  exit_usage);
    }
  }
  return {};
}

std::vector<FoundUnbuilt> read_found_unbuilt(const fs::path& hook_dir) {
  std::vector<FoundUnbuilt> out;
  const std::string text = read_file(hook_dir / "machine.txt").value_or("");
  for (const std::string_view line : lines_of(text)) {
    std::vector<std::string> fields;
    for (std::size_t start = 0; start <= line.size();) {
      const std::size_t end = std::min(line.find('\t', start), line.size());
      fields.emplace_back(line.substr(start, end - start));
      start = end + 1;
    }
    if (fields.size() != 5) continue;
    FoundUnbuilt found;
    found.name = fields[0];
    found.origin = fields[1] == "platform"   ? FoundUnbuilt::Origin::platform
                   : fields[1] == "prebuilt" ? FoundUnbuilt::Origin::prebuilt
                                             : FoundUnbuilt::Origin::machine;
    found.version = fields[2];
    found.folder = fields[3];
    found.files = split(fields[4], '|');
    out.push_back(std::move(found));
  }
  std::ranges::sort(out, {}, &FoundUnbuilt::name);
  return out;
}

std::vector<fs::path> machine_dlls(const std::vector<FoundUnbuilt>& found) {
  const auto dll_in = [](const fs::path& folder) {
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(folder, error)) {
      if (lowered(entry.path().extension().string()) == ".dll") return entry.path();
    }
    return fs::path();
  };
  std::vector<fs::path> out;
  const auto add_one = [&](const fs::path& dll) {
    if (std::ranges::find(out, dll) == out.end()) out.push_back(dll);
  };
  for (const FoundUnbuilt& library : found) {
    if (library.origin != FoundUnbuilt::Origin::machine) continue;
    for (const fs::path file : library.files) {
      const std::string extension = lowered(file.extension().string());
      if (extension == ".dll") add_one(file);
      if (extension != ".lib") continue;
      fs::path folder = file.parent_path();
      for (int i = 0; i < 5 && folder != folder.root_path(); ++i, folder = folder.parent_path()) {
        fs::path dll = dll_in(folder / "bin");
        if (dll.empty()) dll = dll_in(folder);
        if (!dll.empty()) {
          add_one(dll);
          break;
        }
      }
    }
  }
  return out;
}

Error unbuilt_error(std::string_view text, const std::string& buildable, Os os,
                    std::string_view os_release) {
  const std::vector<std::string_view> lines = lines_of(text);
  const std::string name(lines.empty() ? "" : lines[0]);
  const bool missing = lines.size() > 1 && lines[1] == "missing";
  // What follows `word` on each line that starts with it.
  const auto about = [&](std::string_view word) {
    std::vector<std::string> out;
    for (const std::string_view line : lines) {
      if (line.starts_with(word) && line.substr(word.size()).starts_with(' ')) {
        out.emplace_back(line.substr(word.size() + 1));
      }
    }
    return out;
  };
  const auto words = [&](std::string_view word, char by) {
    const std::vector<std::string> found = about(word);
    return found.empty() ? std::vector<std::string>() : split(found.front(), by);
  };
  if (!missing) {
    const std::vector<std::string> made = words("made", '|');
    const std::string package = listed(words("package", ' '));
    const std::vector<std::string> asked = words("asked", '|'); // of its `targets`, those not there
    if (!asked.empty() && !asked.front().empty()) {
      return Error{ticked(name) + ": the CMake package " + package + " has no target " + listed(asked),
                   made.empty() ? "correct `targets` in its entry in mud.toml"
                                : "correct `targets` in its entry in mud.toml: it has " + listed(made)};
    }
    if (made.empty()) {
      return Error{ticked(name) + ": the CMake package " + package + " gives nothing to link",
                   "it may need `components`; or name the library itself with `libs`, or its files "
                   "with `path`"};
    }
    return Error{ticked(name) + ": which targets of the CMake package " + package + " to link is not "
                                                                                    "known",
                 "name them in its entry in mud.toml with `targets = [\"...\"]`: it has " +
                     listed(made)};
  }
  // One name as packages may spell it is said once.
  std::vector<std::string> packages;
  for (std::string& spelled : words("packages", ' ')) {
    if (std::ranges::none_of(packages, [&](const std::string& known) {
          return lowered(known) == lowered(spelled);
        })) {
      packages.push_back(std::move(spelled));
    }
  }
  const std::vector<std::string> modules = words("modules", ' ');
  const std::vector<std::string> library = about("library");
  std::string message = "this machine has no " + ticked(name) + ": ";
  if (!library.empty()) {
    message += "there is no library " + listed(library);
  }
  if (!packages.empty()) {
    message += "CMake finds no package " + listed(packages);
  }
  if (!modules.empty()) {
    message += (packages.empty() ? "" : ", and ") + ("pkg-config finds no module " + listed(modules));
  }
  for (const std::string& said : about("said")) {
    message += "; " + said;
  }
  std::vector<std::string> names = packages;
  names.insert(names.end(), modules.begin(), modules.end());
  names.insert(names.end(), library.begin(), library.end());
  std::string help = install_help(names, modules, os, os_release);
  if (!buildable.empty()) {
    help += ", or have " + std::string(names::tool) + " build it, which needs nothing of the machine: " +
            build_instead(name);
  }
  if (!packages.empty() || !library.empty()) {
    std::string folders;
    std::error_code error;
    for (const std::string& folder : words("searched", '|')) {
      if (fs::is_directory(folder, error)) folders += (folders.empty() ? "" : ", ") + folder;
    }
    help += "; CMake looked in " + (folders.empty() ? "" : folders + " and ") +
            "the folders of CMAKE_PREFIX_PATH, which can name another place";
  }
  return Error{std::move(message), std::move(help)};
}

std::optional<Error> read_unbuilt_error(const fs::path& hook_dir, const Manifest& manifest, Os os,
                                        std::string_view os_release) {
  if (manifest.unbuilt.empty()) return std::nullopt;
  const auto text = read_file(hook_dir / "machine-error.txt");
  if (!text) return std::nullopt;
  const auto index = load_index();
  const std::vector<std::string_view> lines = lines_of(*text); // CMake ends them as the system does
  const std::string_view name = lines.empty() ? std::string_view() : lines.front();
  return unbuilt_error(*text, index ? version_to_build(*index, name, target_system()) : std::string(),
                       os, os_release);
}

} // namespace mud
