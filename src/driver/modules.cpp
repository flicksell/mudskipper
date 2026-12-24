#include "driver/modules.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

#include "driver/uses.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view stamp_file = "stamp.txt";

std::string cmake_string(std::string_view text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\' || c == '$') out += '\\';
    out += c;
  }
  return out + "\"";
}

// A word of a `.pc` file's Cflags or Libs.
std::string pc_word(std::string_view word) {
  std::string out;
  for (const char c : word) {
    if (std::string_view(" \"'\\#()").find(c) != std::string_view::npos) out += '\\';
    if (c == '$') out += '$';
    out += c;
  }
  return out;
}

// A folder as CMake writes one: its FindPkgConfig reads a backslash as the start of an escape.
std::string slashed(const std::string& folder) { return fs::path(folder).generic_string(); }

// The name `-l` takes for a library file, as written: libFoo.a and Foo.lib give Foo. Nothing for
// one whose name a linker does not look for (libz.so.1).
std::optional<std::string> link_name(const fs::path& file) {
  std::string name = file.filename().string();
  if (name.ends_with(".lib") && name.size() > 4) return name.substr(0, name.size() - 4);
  if (!name.starts_with("lib")) return std::nullopt;
  for (const std::string_view extension : {".a", ".so", ".dylib", ".tbd"}) {
    if (name.ends_with(extension) && name.size() > extension.size() + 3) {
      return name.substr(3, name.size() - extension.size() - 3);
    }
  }
  return std::nullopt;
}

std::string target_of(std::size_t index) { return "mud_module_" + std::to_string(index); }

// A project whose program `mud_module_<i>` links what the i-th library's users link.
std::string project_text(const std::vector<const ResolvedPackage*>& packages) {
  std::string text = "cmake_minimum_required(VERSION 3.20)\n"
                     "set(CMAKE_C_STANDARD_LIBRARIES \"\" CACHE STRING \"\")\n"
                     "set(CMAKE_CXX_STANDARD_LIBRARIES \"\" CACHE STRING \"\")\n"
                     "project(mud_modules LANGUAGES C CXX)\n";
  for (std::size_t i = 0; i < packages.size(); ++i) {
    const ResolvedPackage& package = *packages[i];
    const std::set<std::string> links(package.link_targets.begin(), package.link_targets.end());
    text += "add_executable(" + target_of(i) + " main.cpp)\n";
    for (const ExportedPackage& exported : package.meta.packages) {
      std::vector<std::string> components;
      bool wanted = false;
      for (const ExportedTarget& target : exported.targets) {
        if (!links.contains(target.name)) continue;
        wanted = true;
        if (!target.component.empty()) components.push_back(target.component);
      }
      if (!wanted) continue;
      text += "find_package(" + cmake_string(exported.find) + (exported.module_mode ? " MODULE" : "") +
              " REQUIRED";
      if (!components.empty()) text += " COMPONENTS";
      for (const std::string& component : components) text += " " + cmake_string(component);
      text += ")\n";
    }
    for (const std::string& target : package.link_targets) {
      text += "target_link_libraries(" + target_of(i) + " PRIVATE " + cmake_string(target) + ")\n";
    }
  }
  return text;
}

// What each of `packages` is compiled and linked with; nothing when CMake cannot configure them.
Result<std::optional<std::vector<ModuleUse>>>
describe(const std::vector<const ResolvedPackage*>& packages, const ModuleRequest& request,
         const fs::path& work) {
  std::error_code error;
  fs::remove_all(work, error);
  const fs::path build = work / "build";
  const fs::path hook_dir = work / "hook";
  for (const auto& [file, text] :
       {std::pair{std::string("CMakeLists.txt"), project_text(packages)},
        std::pair{std::string("main.cpp"), std::string("int main() {}\n")}}) {
    if (auto written = write_file(work / file, text); !written) {
      return std::unexpected(written.error());
    }
  }
  if (auto written = write_hook_state(hook_dir, request.hook); !written) {
    return std::unexpected(written.error());
  }
  Command configure;
  configure.program = request.cmake;
  configure.base_env = request.environment;
  configure.args = {"-S", work.generic_string(), "-B", build.generic_string(), "-G", "Ninja",
                    "-DCMAKE_MAKE_PROGRAM=" + request.ninja.generic_string()};
  configure.args.insert(configure.args.end(), request.arguments.begin(), request.arguments.end());
  std::vector<fs::path> prefixes;
  for (const KnownPackage& known : request.hook.known) {
    if (!known.prefix.empty()) prefixes.push_back(known.prefix);
  }
  for (std::string& argument : hook_arguments(request.hook_file, hook_dir, prefixes)) {
    configure.args.push_back(std::move(argument));
  }
  configure.args.push_back("--no-warn-unused-cli");
  detail(display(configure));
  auto ran = capture(configure);
  if (!ran) return std::unexpected(ran.error());
  if (ran->exit_code != 0) {
    detail(ran->out + ran->err);
    return std::nullopt;
  }
  auto ninja = read_file(build / "build.ninja");
  if (!ninja) return std::unexpected(ninja.error());
  std::vector<ModuleUse> uses(packages.size());
  each_statement(*ninja, [&](const BuildStatement& statement) {
    for (std::size_t i = 0; i < packages.size(); ++i) {
      const std::string name = target_of(i);
      const std::size_t at = statement.output.find(name);
      if (at == std::string_view::npos) continue;
      const std::string_view after = statement.output.substr(at + name.size());
      if (!after.empty() && std::isdigit(static_cast<unsigned char>(after.front()))) continue;
      if (!statement.link_libraries.empty()) {
        uses[i].link_path = statement.link_path;
        uses[i].link_libraries = statement.link_libraries;
      } else {
        uses[i].defines = statement.defines;
        uses[i].includes = statement.includes;
      }
    }
  });
  return uses;
}

} // namespace

std::vector<std::string> module_names(const std::string& package, const std::string& version,
                                      const std::vector<Installs>& installs) {
  std::vector<std::string> out;
  const auto add = [&](const std::string& name) {
    if (!name.empty() && std::ranges::find(out, name) == out.end()) out.push_back(name);
  };
  for (const Installs& row : installs) {
    if (row.package != package) continue;
    for (const std::string& module : row.modules) add(module);
  }
  std::string major;
  std::string minor;
  std::size_t i = 0;
  const auto digits = [&](std::string& into) {
    while (i < version.size() && std::isdigit(static_cast<unsigned char>(version[i]))) {
      into += version[i++];
    }
  };
  digits(major);
  if (!major.empty() && i < version.size() && version[i] == '.') {
    ++i;
    digits(minor);
  }
  std::vector<std::string> endings = {""};
  if (!major.empty()) {
    endings.insert(endings.end(), {major, "-" + major});
    if (!minor.empty()) {
      endings.insert(endings.end(), {major + "." + minor, "-" + major + "." + minor, major + minor});
    }
  }
  const bool prefixed = package.starts_with("lib") && package.size() > 3;
  for (const std::string& base : {package, prefixed ? package.substr(3) : "lib" + package}) {
    for (const std::string& ending : endings) add(base + ending);
  }
  return out;
}

bool asks_pkg_config(std::string_view cmake_text) {
  std::string text(cmake_text);
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const std::string_view word : {"pkg_check_modules", "pkg_search_module", "pkg_config",
                                      "pkg-config", "pkgconf"}) {
    if (text.find(word) != std::string::npos) return true;
  }
  return false;
}

std::string module_text(const std::string& package, const std::string& version,
                        const fs::path& prefix, const ModuleUse& use) {
  std::string cflags;
  std::set<std::string> seen;
  for (const std::string& folder : include_folders(use.includes)) {
    if (seen.insert(folder).second) cflags += " " + pc_word("-I" + slashed(folder));
  }
  for (const std::string& define : build_words(use.defines)) cflags += " " + pc_word(define);

  // Folders and names, never whole paths of the store's libraries: CMake's FindPkgConfig takes a
  // path for a linker option, which it puts before the objects.
  std::string folders;
  std::string libraries;
  seen.clear();
  const auto add_folder = [&](const std::string& folder) {
    if (seen.insert(folder).second) folders += " " + pc_word("-L" + slashed(folder));
  };
  const std::string root = prefix.parent_path().generic_string() + "/";
  for (const std::string& value : {use.link_path, use.link_libraries}) {
    for (const std::string& word : build_words(value)) {
      // MSVC's linker, which CMake gives folders this way.
      if (word.starts_with("-LIBPATH:") || word.starts_with("/LIBPATH:")) {
        add_folder(word.substr(9));
        continue;
      }
      if (word.starts_with("-L")) {
        add_folder(word.substr(2));
        continue;
      }
      const fs::path file(word);
      const auto name = word.starts_with("-") ? std::nullopt : link_name(file);
      if (!name) {
        libraries += " " + pc_word(word);
        continue;
      }
      if (file.generic_string().starts_with(root)) {
        add_folder(file.parent_path().generic_string());
      }
      libraries += " " + pc_word("-l" + *name);
    }
  }
  return "# Written by mud: `" + package + "` installs no .pc file.\nprefix=" +
         prefix.generic_string() + "\nlibdir=${prefix}/lib\nincludedir=${prefix}/include\n\nName: " +
         package + "\nDescription: " + package + " of mud's store\nVersion: " +
         (version.empty() ? "0" : version) + "\nCflags:" + cflags + "\nLibs:" + folders +
         libraries + "\n";
}

Result<bool> write_modules(const Graph& graph, const ModuleRequest& request) {
  std::vector<const ResolvedPackage*> packages;
  std::set<std::string> taken; // the modules libraries install themselves
  std::string input = request.inputs;
  const std::vector<Installs> installs = load_installs();
  for (const ResolvedPackage& package : graph.packages) {
    if (package.in_tree) continue;
    for (const std::string& dir : package.meta.pkgconfig_dirs) {
      std::error_code error;
      for (fs::directory_iterator it(package.prefix / dir, error), end; !error && it != end;
           it.increment(error)) {
        if (it->path().extension() == ".pc") taken.insert(it->path().stem().string());
      }
    }
    if (!package.meta.pkgconfig_dirs.empty() || package.link_targets.empty()) continue;
    packages.push_back(&package);
    input += '\n' + package.prefix.generic_string() + ' ' + package.meta.version;
    for (const std::string& target : package.link_targets) input += ' ' + target;
    for (const std::string& name : module_names(package.name, package.meta.version, installs)) {
      input += ' ' + name;
    }
  }
  std::error_code error;
  if (packages.empty()) {
    fs::remove_all(request.folder, error);
    return false;
  }
  for (const std::string& name : taken) input += '\n' + name;
  const std::string stamp = sha256_hex(input + project_text(packages));
  if (read_file(request.folder / stamp_file).value_or("") == stamp) return true;
  fs::remove_all(request.folder, error);

  const fs::path work = request.folder / "work";
  std::vector<std::optional<ModuleUse>> uses(packages.size());
  auto together = describe(packages, request, work);
  if (!together) return std::unexpected(together.error());
  for (std::size_t i = 0; i < packages.size(); ++i) {
    if (*together) {
      uses[i] = (**together)[i];
      continue;
    }
    // One of them stops the configure: each by itself, so that the others get theirs.
    auto alone = describe({packages[i]}, request, work);
    if (!alone) return std::unexpected(alone.error());
    if (*alone) {
      uses[i] = (*alone)->front();
    } else {
      warning("`" + packages[i]->name +
              "` installs no .pc file, and CMake cannot say what one would hold: pkg-config does "
              "not find mud's copy");
    }
  }
  for (std::size_t i = 0; i < packages.size(); ++i) {
    if (!uses[i]) continue;
    const ResolvedPackage& package = *packages[i];
    const std::string text =
        module_text(package.name, package.meta.version, package.prefix, *uses[i]);
    for (const std::string& name : module_names(package.name, package.meta.version, installs)) {
      if (!taken.insert(name).second) continue;
      if (auto written = write_file(request.folder / (name + ".pc"), text); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  fs::remove_all(work, error);
  if (auto written = write_file(request.folder / stamp_file, stamp); !written) {
    return std::unexpected(written.error());
  }
  return true;
}

} // namespace mud
