// The install rules of a package: what is known of it, then src/gen/mud-install.cmake, which is
// the same for every package. Rules: docs/contracts/install.md.
#include "gen/install.hpp"

#include <algorithm>
#include <array>
#include <cctype>

#include "gen/fill.hpp"
#include "model/source_kind.hpp"
#include "util/cmake_text.hpp"
#include "util/embedded.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char c) { return std::tolower(c); });
  return out;
}

template <std::size_t N>
bool one_of(const std::array<std::string_view, N>& all, std::string_view one) {
  return std::ranges::find(all, one) != all.end();
}

constexpr std::array<std::string_view, 7> source_endings = {".c",   ".cc", ".cpp", ".cxx",
                                                            ".c++", ".m",  ".mm"};

std::string ending(std::string_view file) {
  const std::string_view name = file.substr(file.rfind('/') + 1);
  const std::size_t dot = name.rfind('.');
  return dot == std::string_view::npos ? std::string() : lower(name.substr(dot));
}

bool hidden(std::string_view file) {
  return file.starts_with('.') || file.find("/.") != std::string_view::npos;
}

std::string set_list(std::string_view name, const std::vector<std::string>& values) {
  std::string out = "set(" + std::string(name);
  for (const std::string& value : values) {
    out += " " + cmake_quoted_item(value);
  }
  return out + (values.empty() ? " \"\")\n" : ")\n");
}

std::string set_flag(std::string_view name, bool value) {
  return "set(" + std::string(name) + (value ? " TRUE)\n" : " FALSE)\n");
}

std::string file_lines(std::string_view command, const std::vector<InstallFile>& files) {
  std::string out;
  for (const InstallFile& one : files) {
    out += std::string(command) +
           (one.filled ? "(\"${CMAKE_CURRENT_BINARY_DIR}/filled/" : "(\"${MUD_PROJECT_DIR}/") +
           cmake_escaped(one.file) + "\" " + cmake_quoted(one.folder) + ")\n";
  }
  return out;
}

// A name as part of a CMake variable's.
std::string variable_part(std::string_view name) {
  std::string out(name);
  std::ranges::replace_if(out, [](unsigned char c) { return std::isalnum(c) == 0; }, '_');
  return out;
}

} // namespace

std::string install_file(std::string_view member) {
  return member.empty() ? "mud-install.cmake" : "member-" + std::string(member) + "-install.cmake";
}

std::vector<InstallFile> installed_headers(const Package& package,
                                           const std::vector<std::string>& files) {
  std::vector<InstallFile> out;
  if (!package.library) {
    return out;
  }
  for (const std::string& folder : package.library->public_includes) {
    const bool whole_project = folder == ".";
    const std::string start = whole_project ? "" : folder + "/";
    std::vector<InstallFile> here;
    for (const std::string& file : files) {
      const bool is_template = std::ranges::any_of(
          package.templates, [&](const Template& one) { return one.file == file; });
      here.push_back({is_template ? file.substr(0, file.size() - 3) : file, {}, is_template});
    }
    for (const auto& [file, unset, filled] : here) {
      if (!file.starts_with(start)) {
        continue;
      }
      const std::string inside = file.substr(start.size());
      const std::string end = ending(inside);
      if (hidden(inside) || one_of(source_endings, end) ||
          (whole_project && (!is_header(inside) || inside.starts_with("tests/")))) {
        continue;
      }
      const std::size_t slash = inside.rfind('/');
      out.push_back({file, slash == std::string::npos ? "include"
                                                      : "include/" + inside.substr(0, slash),
                     filled});
    }
  }
  return out;
}

std::vector<InstallFile> installed_licences(const Package& package,
                                            const std::vector<std::string>& files) {
  constexpr std::array<std::string_view, 6> starts = {"license", "licence", "copying",
                                                      "copyright", "notice", "unlicense"};
  std::vector<InstallFile> out;
  for (const std::string& file : files) {
    const std::string name = lower(file);
    const std::string end = ending(name);
    if (file.find('/') == std::string::npos && !one_of(source_endings, end) &&
        !is_header(name) &&
        std::ranges::any_of(starts, [&](std::string_view s) { return name.starts_with(s); })) {
      out.push_back({file, "share/licenses/" + package.manifest.name});
    }
  }
  return out;
}

std::string find_by_hand(std::string_view find, const std::string& label,
                         const std::vector<std::string>& targets,
                         const std::vector<std::string>& modules, const std::string& header,
                         const std::vector<std::string>& libraries) {
  if (targets.empty()) {
    return {};
  }
  const std::string variable = "${CMAKE_FIND_PACKAGE_NAME}_" + variable_part(label.substr(0, label.find(' ')));
  std::string out;
  if (!find.empty()) {
    out += "find_package(" + cmake_quoted(find) + " QUIET)\n";
  }
  out += "if(NOT TARGET " + cmake_quoted(targets.front()) + ")\n";
  std::string found; // the conditions
  std::string gives; // what the target passes on
  if (!modules.empty()) {
    out += "  find_dependency(PkgConfig)\n  pkg_check_modules(" + variable + " QUIET IMPORTED_TARGET";
    for (const std::string& module : modules) {
      out += " " + cmake_quoted(module);
    }
    out += ")\n";
    found = variable + "_FOUND";
    gives = " INTERFACE \"PkgConfig::" + variable + "\"";
  } else {
    if (!header.empty()) {
      out += "  find_path(" + variable + "_INCLUDE_DIR NAMES " + cmake_quoted(header) + ")\n";
      found = variable + "_INCLUDE_DIR";
    }
    for (std::size_t i = 0; i < libraries.size(); ++i) {
      const std::string one = variable + "_LIBRARY_" + std::to_string(i + 1);
      out += "  find_library(" + one + " NAMES " + cmake_quoted(libraries[i]) + ")\n";
      found += (found.empty() ? "" : " AND ") + one;
      gives += (gives.empty() ? " INTERFACE \"${" : " \"${") + one + "}\"";
    }
  }
  if (found.empty()) {
    found = "FALSE";
  }
  out += "  if(NOT (" + found + "))\n"
         "    set(${CMAKE_FIND_PACKAGE_NAME}_FOUND FALSE)\n"
         "    set(${CMAKE_FIND_PACKAGE_NAME}_NOT_FOUND_MESSAGE \"it needs " + cmake_escaped(label) +
         ", which was not found\")\n"
         "    return()\n"
         "  endif()\n";
  for (const std::string& target : targets) {
    const std::string name = cmake_quoted(target);
    out += "  if(NOT TARGET " + name + ")\n    add_library(" + name + " INTERFACE IMPORTED)\n";
    if (modules.empty() && !header.empty()) {
      out += "    target_include_directories(" + name + " INTERFACE \"${" + variable +
             "_INCLUDE_DIR}\")\n";
    }
    if (!gives.empty()) {
      out += "    target_link_libraries(" + name + gives + ")\n";
    }
    out += "  endif()\n";
  }
  return out + "endif()\n";
}

std::string install_text(const Package& package, const InstallData& data) {
  const Manifest& manifest = package.manifest;
  const Target* library = package.library ? &*package.library : nullptr;
  bool c = false;
  bool cxx = false;
  if (library) {
    for (const std::string& source : library->sources) {
      const SourceKind kind = source_kind(source);
      cxx = cxx || kind == SourceKind::cxx || kind == SourceKind::objcxx;
      c = c || kind == SourceKind::c || kind == SourceKind::objc || kind == SourceKind::assembly;
    }
  }
  std::vector<std::string> features;
  if (cxx || !c) {
    features.push_back("cxx_std_" + std::to_string(manifest.cpp));
  }
  if (c && manifest.c) {
    features.push_back("c_std_" + std::to_string(*manifest.c));
  }
  std::string out = "# Generated by " + std::string(names::tool) + " for `" +
                    std::string(names::tool) + " install`. Do not edit: changes are overwritten.\n";
  out += "set(_mud_name " + cmake_quoted(manifest.name) + ")\n";
  out += "set(_mud_version " +
         cmake_quoted(manifest.version.substr(0, manifest.version.find_first_of("-+"))) + ")\n";
  out += set_flag("_mud_header_only", library && library->lib_type == LibType::header_only);
  out += set_flag("_mud_shared", library && library->lib_type == LibType::shared_lib);
  // The code that the programs share, in src/ alone: nobody else could include a header of it.
  out += set_flag("_mud_private", library && library->lib_type == LibType::static_lib &&
                                      !package.executables.empty() && library->public_includes.empty());
  out += set_flag("_mud_cxx", cxx);
  out += set_flag("_mud_own_shared", data.own_shared);
  out += set_list("_mud_features", features);
  std::vector<std::string> copies;
  for (const std::filesystem::path& file : data.shared) {
    copies.push_back(file.generic_string());
  }
  out += set_list("_mud_copies", copies);
  out += set_list("_mud_own_libraries", data.own_shared_targets);
  std::vector<std::string> gui;
  for (const Target& program : package.executables) {
    if (program.gui) gui.push_back(program.cmake_name);
  }
  out += set_list("_mud_gui", gui);
  out += set_list("_mud_other_targets", data.other_targets);
  out += "set(_mud_public_folders";
  if (library) {
    for (const std::string& folder : library->public_includes) {
      out += " \"${MUD_PROJECT_DIR}/" + cmake_escaped_item(folder) + '"';
    }
    for (const std::string& folder : filled_folders(package, library->public_includes)) {
      out += ' ' + filled_path(folder);
    }
  }
  out += ")\n";
  std::string all;
  for (std::size_t i = 0; i < data.dependencies.size(); ++i) {
    const InstallDependency& one = data.dependencies[i];
    const std::string start = "_mud_dependency_" + std::to_string(i);
    all += " " + std::to_string(i);
    out += "set(" + start + " " + cmake_quoted(one.label) + ")\n";
    out += set_list(start + "_targets", one.targets);
    out += "set(" + start + "_config " + cmake_quoted(one.config) + ")\n";
    out += set_list(start + "_modules", one.modules);
    out += set_list(start + "_libraries", one.libraries);
    out += "set(" + start + "_kind " + cmake_quoted(one.kind) + ")\n";
    if (!one.kind.empty()) {
      out += set_list(start + "_finds", one.finds);
      out += set_list(start + "_components", one.components);
    }
  }
  out += "set(_mud_dependencies" + all + ")\n\n";
  out += embedded_file("src/gen/mud-install.cmake").value_or("");
  out += '\n';
  for (const InstallBeside& one : data.beside) {
    out += "_mud_install_beside(" + one.program + " \"${MUD_PROJECT_DIR}/" +
           cmake_escaped(one.file.file) + "\" " + cmake_quoted(one.file.folder) + ")\n";
  }
  return out + file_lines("_mud_install_header", data.headers) +
         file_lines("_mud_install_licence", data.licences);
}

} // namespace mud
