#include "driver/modules.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

#include "driver/uses.hpp"
#include "inspect/inspect.hpp"
#include "util/cmake_text.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view stamp_file = "stamp.txt";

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

// The file `-l<name>` means in the first of `folders` that has one.
std::optional<fs::path> library_in(const std::vector<fs::path>& folders, const std::string& name) {
  std::error_code error;
  for (const fs::path& folder : folders) {
    for (const std::string& file :
         {"lib" + name + ".so", "lib" + name + ".dylib", "lib" + name + ".a", name + ".lib"}) {
      if (fs::is_regular_file(folder / file, error)) return folder / file;
    }
  }
  return std::nullopt;
}

bool within(const fs::path& root, const fs::path& path) {
  const fs::path relative = path.lexically_normal().lexically_relative(root.lexically_normal());
  return !relative.empty() && *relative.begin() != "..";
}

// Copies of the libraries of store entries whose folders the linker does not search, each under a
// name that no library of the machine has: a module can name a library only as `-l<name>`, which
// is all that ${FOO_LIBRARIES} of a pkg_check_modules keeps of it. Copies and not links, neither
// symbolic, which nothing in .mud may be (util/project_dir.hpp), nor hard, through which what is
// done to a file of the project would be done to the store's.
struct StoreCopies {
  fs::path folder;
  std::vector<std::pair<std::string, fs::path>> unsearched; // the entries: package, prefix
  std::map<std::string, fs::path> files;                    // name for `-l` -> the library

  std::optional<std::pair<fs::path, std::string>> name(const fs::path& file) {
    for (const auto& [package, prefix] : unsearched) {
      if (!within(prefix, file)) continue;
      const std::string base =
          "mud-" + package + "-" + link_name(file).value_or(file.stem().string());
      std::string name = base;
      for (int i = 2; !files.try_emplace(name, file).second && files.at(name) != file; ++i) {
        name = base + "-" + std::to_string(i);
      }
      return std::pair(folder, name);
    }
    return std::nullopt;
  }

  Result<void> write() const {
    std::error_code error;
    if (!files.empty()) fs::create_directories(folder, error);
    for (const auto& [name, file] : files) {
#ifdef _WIN32
      const fs::path copy = folder / (name + ".lib");
#else
      const std::string extension = file.extension().string();
      const fs::path copy =
          folder / ("lib" + name + (extension == ".so" || extension == ".dylib" ? extension : ".a"));
#endif
      if (!error) copy_one_file(file, copy, error);
      if (error) {
        return fail("cannot copy " + file.string() + " to " + copy.string() + ": " +
                    os_message(error));
      }
    }
    return {};
  }
};

// The prefixes of `package`'s entry and of everything it was built against, itself first.
std::vector<fs::path> built_with(const Graph& graph, const ResolvedPackage& package) {
  std::vector<std::string> names = {package.name};
  std::vector<fs::path> prefixes;
  for (std::size_t i = 0; i < names.size(); ++i) {
    const ResolvedPackage* next = graph.find(names[i]);
    if (next == nullptr) continue;
    if (!next->in_tree) prefixes.push_back(next->prefix);
    for (const std::string& dep : next->deps) {
      if (std::ranges::find(names, dep) == names.end()) names.push_back(dep);
    }
  }
  return prefixes;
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
      text += "find_package(" + cmake_quoted(exported.find) + (exported.module_mode ? " MODULE" : "") +
              " REQUIRED";
      if (!components.empty()) text += " COMPONENTS";
      for (const std::string& component : components) text += " " + cmake_quoted(component);
      text += ")\n";
    }
    for (const std::string& target : package.link_targets) {
      text += "target_link_libraries(" + target_of(i) + " PRIVATE " + cmake_quoted(target) + ")\n";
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

namespace {

// `-framework Cocoa` as one word, `-Wl,-framework,Cocoa`: a project that links ${FOO_LDFLAGS} of
// pkg_check_modules gives CMake a list, which takes the second word for a library of that name
// (weechat, `-lSystemConfiguration`).
std::vector<std::string> one_word_frameworks(const std::vector<std::string>& words) {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < words.size(); ++i) {
    if (i + 1 < words.size() && words[i].starts_with('-') && words[i].ends_with("framework")) {
      out.push_back("-Wl," + words[i] + "," + words[i + 1]);
      ++i;
    } else {
      out.push_back(words[i]);
    }
  }
  return out;
}

} // namespace

std::string module_text(const std::string& package, const std::string& version,
                        const fs::path& prefix, const ModuleUse& use, const LinkNamer& namer) {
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
    for (const std::string& word : one_word_frameworks(build_words(value))) {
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
        if (const auto named = namer ? namer(file) : std::nullopt) {
          add_folder(named->first.generic_string());
          libraries += " " + pc_word("-l" + named->second);
          continue;
        }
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

std::optional<std::string> project_module(const std::string& text, const fs::path& file,
                                          const std::vector<fs::path>& prefixes,
                                          const std::set<std::string>& missing,
                                          const LinkNamer& namer) {
  const std::string home = file.parent_path().generic_string();
  auto parsed = parse_pkgconfig(text, {{"pcfiledir", home}});
  if (!parsed) return std::nullopt;
  use_installed_names(*parsed);
  std::vector<fs::path> folders;
  // The store's libraries are static: whoever links one links what it needs itself, which a
  // file for a shared one too calls private and pkg-config gives with `--static` only.
  std::vector<std::string> words = parsed->libs;
  for (const std::string& word : parsed->libs_private) {
    // A CMake list or expression that the library wrote where a flag goes: no linker takes it.
    if (word.find(';') == std::string::npos && word.find("$<") == std::string::npos) {
      words.push_back(word);
    }
  }
  std::string required;
  std::string left; // what no file provides would stop pkg-config
  for (const auto* modules : {&parsed->requires_public, &parsed->requires_private}) {
    for (const auto& [name, op, version] : *modules) {
      std::string& list =
          modules == &parsed->requires_private && missing.contains(name) ? left : required;
      list += (list.empty() ? " " : ", ") + name + (op.empty() ? "" : " " + op + " " + version);
    }
  }
  bool changed = words.size() > parsed->libs.size() || !parsed->requires_private.empty();
  if (std::vector<std::string> joined = one_word_frameworks(words); joined.size() < words.size()) {
    changed = true;
    words = std::move(joined);
  }
  for (const std::string& word : words) {
    const fs::path folder = word.starts_with("-L") ? word.substr(2) : std::string();
    if (std::ranges::any_of(prefixes, [&](const fs::path& prefix) {
          return !folder.empty() && within(prefix, folder);
        })) {
      folders.push_back(folder);
    }
  }
  for (const fs::path& prefix : prefixes) {
    folders.push_back(prefix / "lib");
    folders.push_back(prefix / "lib64");
  }
  std::string libs;
  for (const std::string& word : words) {
    std::optional<std::pair<fs::path, std::string>> named;
    if (word.starts_with("-l") && word.size() > 2) {
      if (const auto library = library_in(folders, word.substr(2))) named = namer(*library);
    }
    if (named) {
      changed = true;
      libs += " " + pc_word("-L" + named->first.generic_string()) + " " +
              pc_word("-l" + named->second);
    } else {
      libs += " " + pc_word(word);
    }
  }
  if (!changed) return std::nullopt;

  std::string out;
  for (std::size_t pos = 0; pos < text.size();) {
    // A line that ends in a backslash goes on in the next.
    std::size_t end = pos;
    do {
      end = text.find('\n', end);
      end = end == std::string::npos ? text.size() : end + 1;
    } while (end < text.size() && end - pos > 1 &&
             (text[end - 2] == '\\' ||
              (text[end - 2] == '\r' && end - pos > 2 && text[end - 3] == '\\')));
    std::string whole = text.substr(pos, end - pos);
    pos = end;
    const std::size_t first = whole.find_first_not_of(" \t");
    const std::string_view start =
        first == std::string::npos ? std::string_view() : std::string_view(whole).substr(first);
    if (start.starts_with("Libs:") || start.starts_with("Libs.private:") ||
        start.starts_with("Requires:") || start.starts_with("Requires.private:")) {
      continue;
    }
    // The copy is elsewhere, and some files build their paths from where they are.
    constexpr std::string_view pcfiledir = "${pcfiledir}";
    for (std::size_t at = 0; (at = whole.find(pcfiledir, at)) != std::string::npos;) {
      whole.replace(at, pcfiledir.size(), home);
      at += home.size();
    }
    out += whole;
  }
  if (!out.empty() && out.back() != '\n') out += '\n';
  if (!required.empty()) out += "Requires:" + required + "\n";
  if (!left.empty()) out += "Requires.private:" + left + "\n";
  return out + "Libs:" + libs + "\n";
}

Result<bool> write_modules(const Graph& graph, const ModuleRequest& request) {
  std::vector<const ResolvedPackage*> packages;
  std::set<std::string> taken; // the modules libraries install themselves
  std::string input = request.inputs;
  const std::vector<Installs> installs = load_installs();
  StoreCopies store_copies{request.folder / "lib", {}, {}};
  if (request.searched) {
    for (const ResolvedPackage& package : graph.packages) {
      if (package.in_tree) continue;
      if (std::ranges::find(*request.searched, package.prefix) == request.searched->end()) {
        store_copies.unsearched.emplace_back(package.name, package.prefix);
      }
    }
  }
  const LinkNamer namer = [&](const fs::path& file) { return store_copies.name(file); };
  std::map<std::string, std::string> copies; // module -> text
  for (const ResolvedPackage& package : graph.packages) {
    if (package.in_tree) continue;
    const std::vector<fs::path> prefixes = built_with(graph, package);
    std::set<std::string> missing;
    for (const UnresolvedRequire& require : package.meta.unresolved_requires) {
      missing.insert(require.module);
    }
    for (const std::string& dir : package.meta.pkgconfig_dirs) {
      std::error_code error;
      for (fs::directory_iterator it(package.prefix / dir, error), end; !error && it != end;
           it.increment(error)) {
        const std::string name = it->path().stem().string();
        if (it->path().extension() != ".pc" || !taken.insert(name).second) continue;
        if (auto copy = project_module(read_file(it->path()).value_or(""), it->path(), prefixes,
                                       missing, namer)) {
          copies.emplace(name, std::move(*copy));
        }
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
  if (packages.empty() && copies.empty()) {
    fs::remove_all(request.folder, error);
    return false;
  }
  for (const std::string& name : taken) input += '\n' + name;
  for (const auto& [name, text] : copies) input += '\n' + name + '\n' + text;
  for (const auto& [name, prefix] : store_copies.unsearched) input += '\n' + prefix.generic_string();
  const std::string stamp = sha256_hex(input + project_text(packages));
  if (read_file(request.folder / stamp_file).value_or("") == stamp) return true;
  fs::remove_all(request.folder, error);

  for (const auto& [name, text] : copies) {
    if (auto written = write_file(request.folder / (name + ".pc"), text); !written) {
      return std::unexpected(written.error());
    }
  }
  const fs::path work = request.folder / "work";
  std::vector<std::optional<ModuleUse>> uses(packages.size());
  Result<std::optional<std::vector<ModuleUse>>> together = std::vector<ModuleUse>();
  if (!packages.empty()) together = describe(packages, request, work);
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
        module_text(package.name, package.meta.version, package.prefix, *uses[i], namer);
    for (const std::string& name : module_names(package.name, package.meta.version, installs)) {
      if (!taken.insert(name).second) continue;
      if (auto written = write_file(request.folder / (name + ".pc"), text); !written) {
        return std::unexpected(written.error());
      }
    }
  }
  fs::remove_all(work, error);
  if (auto copied = store_copies.write(); !copied) return std::unexpected(copied.error());
  if (auto written = write_file(request.folder / stamp_file, stamp); !written) {
    return std::unexpected(written.error());
  }
  return true;
}

} // namespace mud
