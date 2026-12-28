// A CMake package for an entry whose own install defines no target, written by mud into the
// entry so that the hook, the probe and the generated project read it like any other.
// See docs/contracts/interception.md, "Target discovery".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "util/cmake_text.hpp"
#include "util/fs.hpp"
#include "util/result.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kGeneratedDir = "lib/cmake/mud-generated";

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  return out;
}

// A name made from an installed file name or a `.pc` file: it reaches target names and commands.
bool is_valid_name(std::string_view name) {
  if (name.empty()) {
    return false;
  }
  for (std::size_t i = 0; i < name.size(); ++i) {
    const char ch = name[i];
    const bool word = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                      (ch >= '0' && ch <= '9') || ch == '_';
    if (!word && (i == 0 || (ch != '.' && ch != '+' && ch != '-'))) {
      return false;
    }
  }
  return true;
}

fs::path canonical_or_self(const fs::path& path) {
  std::error_code error;
  fs::path out = fs::weakly_canonical(path, error);
  return error ? path.lexically_normal() : out;
}

std::optional<std::string> relative_inside(const fs::path& path, const fs::path& root) {
  const fs::path rel = canonical_or_self(path).lexically_relative(root);
  if (rel.empty() || *rel.begin() == "..") {
    return std::nullopt;
  }
  return rel.generic_string();
}

bool is_static_library(const fs::path& path) {
  const std::string ext = lower(path.extension().string());
  return ext == ".a" || ext == ".lib";
}

// A file name as it can be shown: control characters become '?'.
std::string printable(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    const auto c = static_cast<unsigned char>(ch);
    if (c < 0x20 || c == 0x7f) {
      ch = '?';
    }
  }
  return out;
}

// What the entry holds, as paths relative to its root.
struct Contents {
  std::vector<std::string> pc_files;
  std::vector<std::string> libraries; // static ones and import libraries; or, instead, `shared`
  std::size_t headers = 0;
};

// Of the shared libraries `files`, those with the name a linker looks for: libfoo.so and libfoo.dylib,
// not the versions behind them (libfoo.so.1, libfoo.1.dylib). A name may hold a version itself:
// libusb-1.0.dylib, whose own version is libusb-1.0.0.dylib.
std::vector<std::string> linked_shared_libraries(const std::vector<std::string>& files) {
  std::vector<std::string> out;
  for (const std::string& file : files) {
    fs::path stem = fs::path(file).replace_extension();
    bool behind = false;
    while (!behind && stem.has_extension()) {
      stem.replace_extension();
      behind = std::ranges::find(files, stem.generic_string() + ".dylib") != files.end();
    }
    if (!behind || fs::path(file).extension() == ".so") {
      out.push_back(file);
    }
  }
  return out;
}

Contents survey(const fs::path& root, std::vector<SkippedFile>& skipped) {
  Contents contents;
  std::vector<std::string> shared; // there only when it was asked for
  for (const std::string& rel : list_files(root)) {
    if (rel.starts_with(std::string(kGeneratedDir) + "/")) {
      continue;
    }
    const fs::path path(rel);
    if (path.extension() == ".pc") {
      if (!is_valid_name(path.stem().string())) {
        skipped.push_back(SkippedFile{printable(rel), "its name is not a valid package name"});
        continue;
      }
      contents.pc_files.push_back(rel);
    } else if (is_static_library(path)) {
      contents.libraries.push_back(rel);
    } else if (path.extension() == ".so" || path.extension() == ".dylib") {
      shared.push_back(rel);
    } else if (rel.starts_with("include/")) {
      ++contents.headers;
    }
  }
  if (!shared.empty()) {
    contents.libraries = linked_shared_libraries(shared);
  }
  return contents;
}

struct TargetDef {
  std::string name;
  std::string location; // a CMake expression; empty for an INTERFACE target
  std::vector<std::string> includes;
  std::vector<std::string> definitions;
  std::vector<std::string> compile_options;
  std::vector<std::string> link_libraries;
  std::vector<std::string> link_options;
  bool cxx = false; // a static library of it holds C++
};

// Whether a static library uses the C++ runtime of GCC or Clang: it names one of the runtime's
// functions, or anything in namespace std. (Visual C++'s objects name their runtime themselves.)
bool holds_cxx(const fs::path& library) {
  const auto bytes = read_file(library);
  return bytes && std::ranges::any_of(
                      std::initializer_list<std::string_view>{
                          "__gxx_personality_", "__cxa_throw", "__cxa_guard_", "__cxa_pure_virtual",
                          "__cxxabiv1", "_Znw", "_Zna", "_ZdlPv", "_ZdaPv", "_ZSt", "_ZNSt",
                          "_ZNKSt"},
                      [&](std::string_view name) { return bytes->find(name) != std::string::npos; });
}

class Writer {
public:
  explicit Writer(fs::path root) : root_(std::move(root)) {}

  // A path as the config file spells it: relative to the entry when it is inside it.
  std::string path(const fs::path& path) const {
    if (auto rel = relative_inside(path, root_)) {
      return "${_mud_prefix}/" + cmake_escaped_item(*rel);
    }
    return cmake_escaped_item(path.generic_string());
  }

  void depend_on(const std::string& find) {
    if (std::find(finds_.begin(), finds_.end(), find) == finds_.end()) {
      finds_.push_back(find);
    }
  }

  std::string text(const std::vector<TargetDef>& targets) const {
    std::string out;
    out += "# Written by mud: the entry installs no CMake package that defines a target.\n";
    // Dependencies first: find_dependency() is a macro, so a package of mud's that it loads
    // sets and unsets _mud_prefix in this file's scope.
    if (!finds_.empty()) {
      out += "include(CMakeFindDependencyMacro)\n";
      for (const std::string& find : finds_) {
        out += "find_dependency(" + cmake_quoted_item(find) + ")\n";
      }
    }
    out += "get_filename_component(_mud_prefix \"${CMAKE_CURRENT_LIST_DIR}/../../..\" ABSOLUTE)\n";
    for (const TargetDef& target : targets) {
      const std::string name = cmake_quoted_item(target.name);
      out += "if(NOT TARGET " + name + ")\n";
      out += "  add_library(" + name +
             (target.location.empty() ? " INTERFACE IMPORTED)\n"
             : is_static_library(target.location)
                 ? " STATIC IMPORTED)\n"
                 : " UNKNOWN IMPORTED)\n"); // which is what it is called for a shared one
      std::string properties;
      const auto property = [&](std::string_view key, const std::vector<std::string>& values) {
        if (values.empty()) {
          return;
        }
        std::string joined;
        for (const std::string& value : values) {
          joined += (joined.empty() ? "" : ";") + value;
        }
        properties += "    " + std::string(key) + " \"" + joined + "\"\n";
      };
      if (!target.location.empty()) {
        property("IMPORTED_LOCATION", {target.location});
        if (target.cxx) {
          // A program linked with it needs the C++ runtime, whatever it is written in itself.
          property("IMPORTED_LINK_INTERFACE_LANGUAGES", {"CXX"});
        }
      }
      property("INTERFACE_INCLUDE_DIRECTORIES", target.includes);
      property("INTERFACE_COMPILE_DEFINITIONS", target.definitions);
      property("INTERFACE_COMPILE_OPTIONS", target.compile_options);
      property("INTERFACE_LINK_LIBRARIES", target.link_libraries);
      property("INTERFACE_LINK_OPTIONS", target.link_options);
      if (!properties.empty()) {
        out += "  set_target_properties(" + name + " PROPERTIES\n" + properties + "  )\n";
      }
      out += "endif()\n";
    }
    out += "unset(_mud_prefix)\n";
    return out;
  }

private:
  fs::path root_;
  std::vector<std::string> finds_;
};

bool dir_exists(const fs::path& path) {
  std::error_code error;
  return fs::is_directory(path, error);
}

bool is_file(const fs::path& path) {
  std::error_code error;
  return fs::is_regular_file(path, error);
}

bool path_exists(const fs::path& path) {
  std::error_code error;
  return fs::exists(path, error);
}

// The targets of a dependency that a `Requires` name means, and the packages that define them.
struct Requirement {
  std::vector<std::string> targets;
  std::vector<std::string> finds;
};

// The default targets of `dep` and the packages that define them; nullopt when it has none.
std::optional<Requirement> defaults_of(const BuiltAgainst& dep) {
  const EntryMeta& meta = dep.meta;
  if (meta.default_targets.empty()) {
    return std::nullopt;
  }
  Requirement requirement{meta.default_targets, {}};
  for (const ExportedPackage& package : meta.packages) {
    for (const ExportedTarget& target : package.targets) {
      if (std::find(meta.default_targets.begin(), meta.default_targets.end(), target.name) !=
          meta.default_targets.end()) {
        requirement.finds.push_back(package.find);
        break;
      }
    }
  }
  return requirement;
}

std::optional<Requirement> requirement_from(const BuiltAgainst& dep, const std::string& module) {
  const EntryMeta& meta = dep.meta;
  if (meta.generated && meta.generated->from == "pkg-config") {
    for (const std::string& file : meta.generated->files) {
      if (fs::path(file).stem() == module) {
        return Requirement{{dep.name + "::" + module}, {meta.generated->find}};
      }
    }
  }
  bool named = lower(dep.name) == lower(module);
  for (const ExportedPackage& package : meta.packages) {
    named = named || lower(package.find) == lower(module);
  }
  for (const std::string& dir : meta.pkgconfig_dirs) {
    named = named || is_file(dep.prefix / dir / (module + ".pc"));
  }
  return named ? defaults_of(dep) : std::nullopt;
}

void add_unique(std::vector<std::string>& list, std::string item) {
  if (std::find(list.begin(), list.end(), item) == list.end()) {
    list.push_back(std::move(item));
  }
}

// Links a target to `requirement`, and the package to what defines it.
void link_requirement(TargetDef& target, const Requirement& requirement, Writer& writer) {
  for (const std::string& linked : requirement.targets) {
    add_unique(target.link_libraries, cmake_escaped_item(linked));
  }
  for (const std::string& find : requirement.finds) {
    writer.depend_on(find);
  }
}

// Flags that name an include folder, joined to it or followed by it.
constexpr std::string_view kIncludeFlags[] = {"-isystem", "-iquote", "-idirafter", "-iframework",
                                              "-I"};

// The absolute paths in a flag: at its start, after `=`, `,` or `:`, or after a flag made of
// letters (`-include/x.h`), each up to the next `,` or `:`.
std::vector<fs::path> paths_in_flag(std::string_view arg) {
  std::vector<fs::path> out;
  for (std::size_t i = 0; i < arg.size(); ++i) {
    if (arg[i] != '/') {
      continue;
    }
    bool start = i == 0 || arg[i - 1] == '=' || arg[i - 1] == ',' || arg[i - 1] == ':';
    if (!start && arg.front() == '-') {
      start = std::all_of(arg.begin() + 1, arg.begin() + static_cast<std::ptrdiff_t>(i),
                          [](char ch) {
                            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
                          });
    }
    if (!start) {
      continue;
    }
    std::size_t end = arg.find_first_of(",:", i);
    end = end == std::string_view::npos ? arg.size() : end;
    out.emplace_back(arg.substr(i, end - i));
    i = end;
  }
  return out;
}

// Linker options that say how the libraries after them are linked, and what ends each.
constexpr std::pair<std::string_view, std::string_view> kLinkerSpans[] = {
    {"--whole-archive", "--no-whole-archive"},
    {"--start-group", "--end-group"},
    {"-(", "-)"},
    {"--push-state", "--pop-state"}};

// The options `libs[at]` hands to the linker (`-Wl,a,b`, or `-Xlinker` and the next, which `at`
// then moves to); none for any other flag.
std::vector<std::string> linker_options(const std::vector<std::string>& libs, std::size_t& at) {
  std::vector<std::string> out;
  if (libs[at] == "-Xlinker" && at + 1 < libs.size()) {
    out.push_back(libs[++at]);
  } else if (libs[at].starts_with("-Wl,")) {
    std::string_view rest = std::string_view(libs[at]).substr(4);
    while (!rest.empty()) {
      const std::string_view option = rest.substr(0, rest.find(','));
      out.emplace_back(option);
      rest.remove_prefix(std::min(option.size() + 1, rest.size()));
    }
  }
  return out;
}

// Where in `libs` the span of libraries that `libs[at]` opens ends: past the flag that closes it.
// `at` when it opens none, or one that nothing closes.
std::size_t linker_span_end(const std::vector<std::string>& libs, std::size_t at) {
  std::string_view close;
  for (std::size_t i = at; i < libs.size(); ++i) {
    for (const std::string& option : linker_options(libs, i)) {
      if (!close.empty()) {
        if (option == close) {
          return i + 1;
        }
        continue;
      }
      for (const auto& [opens, closes] : kLinkerSpans) {
        close = option == opens ? closes : close;
      }
    }
    if (close.empty()) {
      return at;
    }
  }
  return at;
}

// Turns the `.pc` files of an entry into targets, checking every path they name.
class PcTranslator {
public:
  PcTranslator(std::string name, fs::path root, const std::vector<BuiltAgainst>& built_against,
               const Roots& roots, Writer& writer, std::vector<SkippedFile>& skipped)
      : name_(std::move(name)), root_(std::move(root)), built_against_(built_against),
        writer_(writer), skipped_(skipped) {
    // What a generated package may name: the entry, what it was built against, and the
    // platform's part of the platform roots.
    allowed_.allowed.push_back(root_);
    for (const BuiltAgainst& dep : built_against) {
      allowed_.allowed.push_back(dep.prefix);
    }
    allowed_.platform = roots.platform;
    allowed_.platform_contents = roots.platform_contents;
    allowed_.linker_dirs = roots.linker_dirs;
    allowed_.sdks = roots.sdks;
  }

  Result<std::vector<TargetDef>> targets(const Contents& contents) {
    for (const std::string& rel : contents.pc_files) {
      local_.insert(fs::path(rel).stem().string());
    }
    std::vector<TargetDef> out;
    for (const std::string& rel : contents.pc_files) {
      auto target = translate(rel, contents);
      if (!target) {
        return std::unexpected(target.error());
      }
      out.push_back(std::move(*target));
    }
    return out;
  }

private:
  void skip(const std::string& rel, std::string reason) {
    skipped_.push_back(SkippedFile{rel, std::move(reason)});
  }

  // Fails when `path` exists and the generated package may not name it.
  Result<void> check(const fs::path& path, const std::string& rel) const {
    if (path_exists(path) && !allowed_path(path, allowed_)) {
      return fail(rel + " names " + path.generic_string() + ", which is on the machine",
                  "declare the package it belongs to as a dependency, or switch the feature off "
                  "with `options`");
    }
    return {};
  }

  Result<void> check_flag(std::string_view arg, const std::string& rel) const {
    for (const fs::path& path : paths_in_flag(arg)) {
      if (auto checked = check(path, rel); !checked) {
        return checked;
      }
    }
    return {};
  }

  Result<TargetDef> translate(const std::string& rel, const Contents& contents) {
    const fs::path file = root_ / rel;
    auto text = read_file(file);
    if (!text) {
      return std::unexpected(text.error());
    }
    auto pc = parse_pkgconfig(*text, {{"pcfiledir", file.parent_path().generic_string()},
                                      {"pc_sysrootdir", "/"},
                                      {"pc_top_builddir", "$(top_builddir)"}});
    if (!pc) {
      return fail("cannot read " + rel + ": " + pc.error().message);
    }
    use_installed_names(*pc);
    TargetDef target;
    target.name = name_ + "::" + fs::path(rel).stem().string();
    const auto expression = [&](std::string_view arg) {
      if (arg.find("$<") == std::string_view::npos) {
        return false;
      }
      skip(rel, "a flag holds a generator expression");
      return true;
    };

    for (std::size_t i = 0; i < pc->cflags.size(); ++i) {
      const std::string& arg = pc->cflags[i];
      if (expression(arg)) {
        continue;
      }
      std::optional<std::string> dir;
      for (const std::string_view flag : kIncludeFlags) {
        if (arg == flag && i + 1 < pc->cflags.size()) {
          dir = pc->cflags[++i];
        } else if (arg.starts_with(flag) && arg.size() > flag.size()) {
          dir = arg.substr(flag.size());
        }
        if (dir) {
          break;
        }
      }
      if (!dir) {
        if (auto checked = check_flag(arg, rel); !checked) {
          return std::unexpected(checked.error());
        }
        if (arg.starts_with("-D") && arg.size() > 2) {
          const std::string define = arg.substr(2);
          (cmake_drops_definition(define) ? target.compile_options : target.definitions)
              .push_back(cmake_escaped_definition(define));
        } else {
          target.compile_options.push_back(cmake_escaped_item(arg));
        }
        continue;
      }
      if (expression(*dir)) {
        continue;
      }
      // A relative folder is the entry's, and must stay inside it.
      const fs::path path = fs::path(*dir).is_absolute() ? fs::path(*dir) : root_ / *dir;
      if (!fs::path(*dir).is_absolute() && !relative_inside(path, root_)) {
        skip(rel, "an include folder leaves the entry");
        continue;
      }
      if (auto checked = check(path, rel); !checked) {
        return std::unexpected(checked.error());
      }
      // An include folder that does not exist would make the target unusable for nothing.
      if (dir_exists(path)) {
        add_unique(target.includes, writer_.path(path));
      }
    }

    std::vector<std::string> libs = pc->libs;
    libs.insert(libs.end(), pc->libs_private.begin(), pc->libs_private.end());
    std::vector<fs::path> search;
    for (std::size_t i = 0; i < libs.size(); ++i) {
      if (libs[i].starts_with("-L") && libs[i].size() > 2) {
        search.emplace_back(libs[i].substr(2));
      } else if (libs[i] == "-L" && i + 1 < libs.size()) {
        search.emplace_back(libs[i + 1]);
      }
    }
    const auto find_library = [&](const std::string& lib) -> std::optional<fs::path> {
      const std::string names[] = {"lib" + lib + ".so", "lib" + lib + ".dylib",
                                   "lib" + lib + ".a", lib + ".lib"};
      for (const fs::path& dir : search) {
        for (const std::string& candidate : names) {
          if (is_file(dir / candidate) && relative_inside(dir / candidate, root_)) {
            return dir / candidate;
          }
        }
      }
      for (const std::string& rel_lib : contents.libraries) {
        for (const std::string& candidate : names) {
          if (fs::path(rel_lib).filename() == candidate) {
            return root_ / rel_lib;
          }
        }
      }
      return std::nullopt;
    };

    // A library file, the entry's or one the generated package may name; none for one left out.
    const auto library_file = [&](const std::string& arg) -> Result<std::optional<fs::path>> {
      const fs::path path = fs::path(arg).is_absolute() ? fs::path(arg) : root_ / arg;
      if (!fs::path(arg).is_absolute() && !relative_inside(path, root_)) {
        skip(rel, "a library file leaves the entry");
        return std::nullopt;
      }
      if (!is_file(path)) {
        skip(rel, "a library file does not exist");
        return std::nullopt;
      }
      if (auto checked = check(path, rel); !checked) {
        return std::unexpected(checked.error());
      }
      return path;
    };
    // `libs[from]` to `libs[to]`, libraries between linker options that apply to them alone, as
    // one flag: CMake moves the libraries of a target and its link options apart, and drops an
    // option that comes twice.
    const auto linker_span = [&](std::size_t from, std::size_t to) -> Result<std::string> {
      std::string span = "-Wl";
      const auto add_library = [&](const std::string& name) {
        const auto found = find_library(name);
        span += "," + (found ? writer_.path(*found) : "-l" + cmake_escaped_item(name));
      };
      for (std::size_t i = from; i < to; ++i) {
        const std::string& arg = libs[i];
        if (expression(arg)) {
          continue;
        }
        if (arg.starts_with("-L")) {
          i += arg == "-L" ? 1 : 0;
        } else if (const auto options = linker_options(libs, i); !options.empty()) {
          for (const std::string& option : options) {
            if (auto checked = check_flag(option, rel); !checked) {
              return std::unexpected(checked.error());
            }
            if (option.starts_with("-l") && option.size() > 2) {
              add_library(option.substr(2));
            } else {
              span += "," + cmake_escaped_item(option);
            }
          }
        } else if (arg.starts_with("-l") && arg.size() > 2) {
          add_library(arg.substr(2));
        } else if (arg.starts_with("-")) {
          target.link_options.push_back(cmake_escaped_item(arg));
        } else if (const auto named = library_file(arg); !named) {
          return std::unexpected(named.error());
        } else if (*named) {
          span += "," + writer_.path(**named);
        }
      }
      return span;
    };

    std::vector<std::string> libraries;
    std::vector<std::string> flags;
    bool spans = false;
    for (std::size_t i = 0; i < libs.size(); ++i) {
      const std::string& arg = libs[i];
      if (expression(arg)) {
        continue;
      }
      if (const std::size_t end = linker_span_end(libs, i); end != i) {
        auto span = linker_span(i, end);
        if (!span) {
          return std::unexpected(span.error());
        }
        libraries.push_back(std::move(*span));
        spans = true;
        i = end - 1;
      } else if (arg.starts_with("-L")) {
        i += arg == "-L" ? 1 : 0;
      } else if (arg.starts_with("-l") && arg.size() > 2) {
        if (auto found = find_library(arg.substr(2))) {
          target.cxx = target.cxx || holds_cxx(*found);
          add_unique(libraries, writer_.path(*found));
        } else if (const std::string system = arg.substr(2) + ".lib";
                   std::ranges::any_of(allowed_.linker_dirs, [&](const fs::path& dir) {
                     return is_file(dir / system);
                   })) {
          add_unique(flags, cmake_escaped_item(system)); // Visual C++'s linker ignores -l
        } else {
          add_unique(flags, cmake_escaped_item(arg));
        }
      } else if (arg == "-framework" && i + 1 < libs.size()) {
        if (!expression(libs[++i])) {
          add_unique(flags, "-framework " + cmake_escaped_item(libs[i]));
        }
      } else if (arg.starts_with("-")) {
        if (auto checked = check_flag(arg, rel); !checked) {
          return std::unexpected(checked.error());
        }
        target.link_options.push_back(cmake_escaped_item(arg));
      } else if (arg.find('/') != std::string::npos || is_static_library(arg)) {
        const auto named = library_file(arg);
        if (!named) {
          return std::unexpected(named.error());
        }
        if (*named) {
          const bool own = relative_inside(**named, root_) && is_static_library(**named);
          target.cxx = target.cxx || (own && holds_cxx(**named));
          add_unique(own ? libraries : flags, writer_.path(**named));
        }
      } else {
        add_unique(flags, cmake_escaped_item(arg));
      }
    }
    if (spans) {
      // Every library in its place among them: none is the target's own file.
      target.link_libraries = std::move(libraries);
    } else if (!libraries.empty()) {
      target.location = libraries.front();
      target.link_libraries.assign(libraries.begin() + 1, libraries.end());
    }

    std::vector<PkgConfigModule> modules = pc->requires_public;
    modules.insert(modules.end(), pc->requires_private.begin(), pc->requires_private.end());
    for (const auto& [module, op, version] : modules) {
      if (!is_valid_name(module)) {
        skip(rel, "a required module's name is not a valid package name");
        continue;
      }
      if (local_.contains(module)) {
        add_unique(target.link_libraries, cmake_escaped_item(name_ + "::" + module));
        continue;
      }
      for (const BuiltAgainst& dep : built_against_) {
        if (auto requirement = requirement_from(dep, module)) {
          link_requirement(target, *requirement, writer_);
          break;
        }
      }
    }
    // `-l` and `-framework` flags after the libraries and the targets they need, in the order
    // of a static link line.
    for (std::string& flag : flags) {
      add_unique(target.link_libraries, std::move(flag));
    }
    return target;
  }

  std::string name_;
  fs::path root_;
  const std::vector<BuiltAgainst>& built_against_;
  Roots allowed_;
  Writer& writer_;
  std::vector<SkippedFile>& skipped_;
  std::set<std::string> local_;
};

std::string count(std::size_t n, std::string_view one, std::string_view many) {
  return std::to_string(n) + " " + std::string(n == 1 ? one : many);
}

} // namespace

bool installs_library(const fs::path& prefix) {
  std::vector<SkippedFile> skipped;
  const Contents contents = survey(canonical_or_self(prefix), skipped);
  return contents.headers > 0 || !contents.libraries.empty() || !contents.pc_files.empty() ||
         !skipped.empty();
}

Result<GeneratedPackage> generate_package(std::string_view name, const fs::path& prefix,
                                          const std::vector<ExportedPackage>& found,
                                          const std::vector<BuiltAgainst>& built_against,
                                          const Roots& roots, std::vector<SkippedFile>& skipped) {
  const fs::path root = canonical_or_self(prefix);
  const std::string pkg(name);
  const Contents contents = survey(root, skipped);

  GeneratedPackage generated;
  generated.find = pkg;
  for (const ExportedPackage& package : found) {
    if (lower(package.find) == lower(pkg)) {
      generated.find = pkg + "-mud";
    }
  }

  Writer writer(root);
  std::vector<TargetDef> targets;
  const bool headers = contents.headers > 0;
  if (!contents.pc_files.empty()) {
    PcTranslator translator(pkg, root, built_against, roots, writer, skipped);
    auto from_pc = translator.targets(contents);
    if (!from_pc) {
      return std::unexpected(from_pc.error());
    }
    targets = std::move(*from_pc);
    generated.from = "pkg-config";
    generated.files = contents.pc_files;
  } else if (headers && contents.libraries.size() <= 1) {
    TargetDef target;
    target.name = pkg + "::" + pkg;
    target.includes.push_back(writer.path(root / "include"));
    generated.files = {"include"};
    generated.from = "headers";
    if (!contents.libraries.empty()) {
      target.location = writer.path(root / contents.libraries.front());
      target.cxx = holds_cxx(root / contents.libraries.front());
      generated.from = "library";
      generated.files.push_back(contents.libraries.front());
    }
    // What the entry was built against, as a `.pc` file's Requires would bring it.
    for (const BuiltAgainst& dep : built_against) {
      if (auto requirement = defaults_of(dep)) {
        link_requirement(target, *requirement, writer);
      }
    }
    targets.push_back(std::move(target));
  } else {
    std::string message = "`" + pkg + "` installs no CMake package";
    if (!found.empty()) {
      message = "the CMake package of `" + pkg + "` defines no target";
      for (const ExportedPackage& package : found) {
        message += (&package == &found.front() ? " (" : ", ") + package.find;
      }
      message += ")";
    }
    std::string held = count(contents.headers, "header file", "header files") + " under include/, " +
                       count(contents.libraries.size(), "static library", "static libraries");
    for (std::size_t i = 0; i < contents.libraries.size() && i < 3; ++i) {
      held += (i == 0 ? " (" : ", ") + contents.libraries[i];
    }
    if (contents.libraries.size() > 3) {
      held += ", ...";
    }
    held += contents.libraries.empty() ? "" : ")";
    return fail(message, "it installs " + held +
                             " and no .pc file; mud makes a package from .pc files, from headers "
                             "alone, or from headers and exactly one static library");
  }

  const fs::path config = root / kGeneratedDir / (generated.find + "Config.cmake");
  if (auto written = write_file(config, writer.text(targets)); !written) {
    return std::unexpected(written.error());
  }
  return generated;
}

} // namespace mud
