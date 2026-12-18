// A CMake package for an entry whose own install defines no target, written by mud into the
// entry so that the hook, the probe and the generated project read it like any other.
// See docs/contracts/interception.md, "Target discovery".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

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

std::string escaped(std::string_view text) {
  std::string out;
  for (const char ch : text) {
    if (ch == '\\' || ch == '"' || ch == '$') {
      out.push_back('\\');
    }
    out.push_back(ch);
  }
  return out;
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

// What the entry holds, as paths relative to its root.
struct Contents {
  std::vector<std::string> pc_files;
  std::vector<std::string> libraries;
  std::size_t headers = 0;
};

Contents survey(const fs::path& root) {
  Contents contents;
  for (const std::string& rel : list_files(root)) {
    if (rel.starts_with(std::string(kGeneratedDir) + "/")) {
      continue;
    }
    const fs::path path(rel);
    if (path.extension() == ".pc") {
      contents.pc_files.push_back(rel);
    } else if (is_static_library(path)) {
      contents.libraries.push_back(rel);
    } else if (rel.starts_with("include/")) {
      ++contents.headers;
    }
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
};

class Writer {
public:
  Writer(std::string name, fs::path root) : name_(std::move(name)), root_(std::move(root)) {}

  // A path as the config file spells it: relative to the entry when it is inside it.
  std::string path(const fs::path& path) const {
    if (auto rel = relative_inside(path, root_)) {
      return "${_mud_prefix}/" + escaped(*rel);
    }
    return escaped(path.generic_string());
  }

  void depend_on(const std::string& find) {
    if (std::find(finds_.begin(), finds_.end(), find) == finds_.end()) {
      finds_.push_back(find);
    }
  }

  std::string text(const std::vector<TargetDef>& targets, std::string_view made_from) const {
    std::string out;
    out += "# Written by mud: `" + name_ + "` installs no CMake package that defines a target.\n";
    out += "# Made from " + std::string(made_from) + ".\n";
    out += "get_filename_component(_mud_prefix \"${CMAKE_CURRENT_LIST_DIR}/../../..\" ABSOLUTE)\n";
    if (!finds_.empty()) {
      out += "include(CMakeFindDependencyMacro)\n";
      for (const std::string& find : finds_) {
        out += "find_dependency(" + find + ")\n";
      }
    }
    for (const TargetDef& target : targets) {
      out += "if(NOT TARGET " + target.name + ")\n";
      out += "  add_library(" + target.name +
             (target.location.empty() ? " INTERFACE IMPORTED)\n" : " STATIC IMPORTED)\n");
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
      }
      property("INTERFACE_INCLUDE_DIRECTORIES", target.includes);
      property("INTERFACE_COMPILE_DEFINITIONS", target.definitions);
      property("INTERFACE_COMPILE_OPTIONS", target.compile_options);
      property("INTERFACE_LINK_LIBRARIES", target.link_libraries);
      property("INTERFACE_LINK_OPTIONS", target.link_options);
      if (!properties.empty()) {
        out += "  set_target_properties(" + target.name + " PROPERTIES\n" + properties + "  )\n";
      }
      out += "endif()\n";
    }
    out += "unset(_mud_prefix)\n";
    return out;
  }

private:
  std::string name_;
  fs::path root_;
  std::vector<std::string> finds_;
};

bool is_directory(const fs::path& path) {
  std::error_code error;
  return fs::is_directory(path, error);
}

bool is_file(const fs::path& path) {
  std::error_code error;
  return fs::is_regular_file(path, error);
}

// The targets of a dependency that a `Requires` name means, and the packages that define them.
struct Requirement {
  std::vector<std::string> targets;
  std::vector<std::string> finds;
};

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
  if (!named || meta.default_targets.empty()) {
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

// One target per `.pc` file.
Result<std::vector<TargetDef>> targets_from_pc(const std::string& name, const fs::path& root,
                                               const Contents& contents,
                                               const std::vector<BuiltAgainst>& built_against,
                                               Writer& writer) {
  std::set<std::string> local;
  for (const std::string& rel : contents.pc_files) {
    local.insert(fs::path(rel).stem().string());
  }
  std::vector<TargetDef> targets;
  for (const std::string& rel : contents.pc_files) {
    const fs::path file = root / rel;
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
    TargetDef target;
    target.name = name + "::" + fs::path(rel).stem().string();

    for (std::size_t i = 0; i < pc->cflags.size(); ++i) {
      const std::string& arg = pc->cflags[i];
      std::string dir;
      if (arg.starts_with("-I") && arg.size() > 2) {
        dir = arg.substr(2);
      } else if ((arg == "-I" || arg == "-isystem") && i + 1 < pc->cflags.size()) {
        dir = pc->cflags[++i];
      } else if (arg.starts_with("-D") && arg.size() > 2) {
        target.definitions.push_back(escaped(arg.substr(2)));
        continue;
      } else {
        target.compile_options.push_back(escaped(arg));
        continue;
      }
      // An include folder that does not exist would make the target unusable for nothing.
      if (is_directory(dir)) {
        const std::string spelled = writer.path(dir);
        if (std::find(target.includes.begin(), target.includes.end(), spelled) ==
            target.includes.end()) {
          target.includes.push_back(spelled);
        }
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
      const std::string names[] = {"lib" + lib + ".a", lib + ".lib"};
      for (const fs::path& dir : search) {
        for (const std::string& candidate : names) {
          if (is_file(dir / candidate) && relative_inside(dir / candidate, root)) {
            return dir / candidate;
          }
        }
      }
      for (const std::string& rel_lib : contents.libraries) {
        for (const std::string& candidate : names) {
          if (fs::path(rel_lib).filename() == candidate) {
            return root / rel_lib;
          }
        }
      }
      return std::nullopt;
    };

    std::vector<std::string> libraries;
    std::vector<std::string> flags;
    const auto add_unique = [](std::vector<std::string>& list, std::string item) {
      if (std::find(list.begin(), list.end(), item) == list.end()) {
        list.push_back(std::move(item));
      }
    };
    for (std::size_t i = 0; i < libs.size(); ++i) {
      const std::string& arg = libs[i];
      if (arg.starts_with("-L")) {
        i += arg == "-L" ? 1 : 0;
      } else if (arg.starts_with("-l") && arg.size() > 2) {
        if (auto found = find_library(arg.substr(2))) {
          add_unique(libraries, writer.path(*found));
        } else {
          add_unique(flags, escaped(arg));
        }
      } else if (arg == "-framework" && i + 1 < libs.size()) {
        add_unique(flags, "-framework " + escaped(libs[++i]));
      } else if (is_static_library(arg) && is_file(arg) && relative_inside(arg, root)) {
        add_unique(libraries, writer.path(arg));
      } else if (arg.starts_with("-")) {
        target.link_options.push_back(escaped(arg));
      } else {
        add_unique(flags, escaped(arg));
      }
    }
    if (!libraries.empty()) {
      target.location = libraries.front();
      target.link_libraries.assign(libraries.begin() + 1, libraries.end());
    }

    std::vector<std::string> modules = pc->requires_public;
    modules.insert(modules.end(), pc->requires_private.begin(), pc->requires_private.end());
    for (const std::string& module : modules) {
      if (local.contains(module)) {
        add_unique(target.link_libraries, name + "::" + module);
        continue;
      }
      for (const BuiltAgainst& dep : built_against) {
        if (auto requirement = requirement_from(dep, module)) {
          for (std::string& linked : requirement->targets) {
            add_unique(target.link_libraries, std::move(linked));
          }
          for (const std::string& find : requirement->finds) {
            writer.depend_on(find);
          }
          break;
        }
      }
    }
    // `-l` and `-framework` flags after the libraries and the targets they need, in the order
    // of a static link line.
    for (std::string& flag : flags) {
      add_unique(target.link_libraries, std::move(flag));
    }
    targets.push_back(std::move(target));
  }
  return targets;
}

std::string count(std::size_t n, std::string_view one, std::string_view many) {
  return std::to_string(n) + " " + std::string(n == 1 ? one : many);
}

} // namespace

Result<GeneratedPackage> generate_package(std::string_view name, const fs::path& prefix,
                                          const std::vector<ExportedPackage>& found,
                                          const std::vector<BuiltAgainst>& built_against) {
  const fs::path root = canonical_or_self(prefix);
  const std::string pkg(name);
  const Contents contents = survey(root);

  GeneratedPackage generated;
  generated.find = pkg;
  for (const ExportedPackage& package : found) {
    if (lower(package.find) == lower(pkg)) {
      generated.find = pkg + "-mud";
    }
  }

  Writer writer(pkg, root);
  std::vector<TargetDef> targets;
  const bool headers = contents.headers > 0;
  if (!contents.pc_files.empty()) {
    auto from_pc = targets_from_pc(pkg, root, contents, built_against, writer);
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
      generated.from = "library";
      generated.files.push_back(contents.libraries.front());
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

  std::string made_from;
  for (const std::string& file : generated.files) {
    made_from += (made_from.empty() ? "" : ", ") + file;
  }
  const fs::path config =
      root / kGeneratedDir / (generated.find + "Config.cmake");
  if (auto written = write_file(config, writer.text(targets, made_from)); !written) {
    return std::unexpected(written.error());
  }
  return generated;
}

} // namespace mud
