#include "gen/fill.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "util/cmake_text.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

constexpr std::string_view filled = "${CMAKE_CURRENT_BINARY_DIR}/filled/";

std::string commit_target(const Package& package) {
  return "mud_commit_" + package.manifest.name;
}

} // namespace

std::string package_file(const Package& package, std::string_view file) {
  const bool made = std::ranges::any_of(
      package.templates, [&](const Template& one) { return one.output() == file; });
  return made ? filled_path(file) : "\"${MUD_PROJECT_DIR}/" + cmake_escaped_item(file) + '"';
}

std::string filled_path(std::string_view folder) {
  return '"' + std::string(filled) + cmake_escaped_item(folder) + '"';
}

std::vector<std::string> filled_folders(const Package& package,
                                        const std::vector<std::string>& folders) {
  std::vector<std::string> out;
  for (const std::string& folder : folders) {
    if (std::ranges::any_of(package.templates, [&](const Template& one) {
          return folder == "." || one.file.starts_with(folder + "/");
        })) {
      out.push_back(folder);
    }
  }
  return out;
}

std::vector<std::string> filled_beside(const Package& package, const Target& target) {
  const auto folder_of = [](const std::string& file) {
    const std::size_t slash = file.rfind('/');
    return slash == std::string::npos ? std::string(".") : file.substr(0, slash);
  };
  std::set<std::string> folders;
  for (const Template& one : package.templates) {
    if (std::ranges::any_of(target.sources, [&](const std::string& source) {
          return folder_of(source) == folder_of(one.file);
        })) {
      folders.insert(folder_of(one.file));
    }
  }
  return {folders.begin(), folders.end()};
}

bool has_commit(const Package& package) {
  return std::ranges::any_of(package.templates, &Template::has_commit);
}

std::string fill_text(const Package& package, std::string_view gen_dir) {
  if (package.templates.empty()) return {};
  std::map<std::string, std::string> values;
  std::set<std::string> of_cmake;
  std::string files;
  std::string with_commit; // the list of them
  std::string outputs;
  std::string inputs;
  std::string made; // all that belongs in the folder
  for (const Template& one : package.templates) {
    values.merge(template_values(one, package.manifest));
    for (const std::string& name : one.names) {
      if (name.starts_with("CMAKE_") && !values.contains(name)) of_cmake.insert(name);
    }
    const std::string output = cmake_escaped(one.output());
    // The build fills in the commit, in what the configure leaves beside the file.
    const bool later = one.has_commit() && !gen_dir.empty();
    const std::string to = "\"" + std::string(filled) + output + (later ? ".in\"" : "\"");
    files += "  configure_file(\"${MUD_PROJECT_DIR}/" + cmake_escaped(one.file) + "\" " + to +
             (one.braces ? "" : " @ONLY") + ")\n";
    made += " \"" + cmake_escaped_item(one.output()) + "\"";
    if (later) {
      made += " \"" + cmake_escaped_item(one.output()) + ".in\"";
      with_commit += (with_commit.empty() ? "" : ";") + cmake_escaped_item(one.output());
      outputs += " \"" + std::string(filled) + output + '"';
      inputs += ' ' + to;
    }
  }

  std::string out = "\n# Files that mud fills in.\nblock()\n";
  // What a template made that has gone, or has another name: the code would still find it.
  const std::string folder = std::string(filled.substr(0, filled.size() - 1));
  out += "  file(GLOB_RECURSE left RELATIVE \"" + folder + "\" \"" + std::string(filled) + "*\")\n"
         "  list(REMOVE_ITEM left \"commit.d\"" + made + ")\n"
         "  foreach(file IN LISTS left)\n"
         "    file(REMOVE \"" + std::string(filled) + "${file}\")\n"
         "  endforeach()\n";
  for (const std::string& name : of_cmake) {
    out += "  if(NOT DEFINED " + name + ")\n    message(FATAL_ERROR \"" + std::string(names::tool) +
           ": a file to fill in has @" + name + "@, a variable that CMake does not set here\")\n" +
           "  endif()\n";
  }
  for (const auto& [name, value] : values) {
    out += "  set(" + name + " " + cmake_quoted(value) + ")\n";
  }
  if (has_commit(package)) {
    out += "  set(" + std::string(commit_name) + " \"" +
           (gen_dir.empty() ? "unknown" : "@" + std::string(commit_name) + "@") + "\")\n";
  }
  out += files + "endblock()\n";
  if (with_commit.empty()) return out;

  const std::string script = "\"" + std::string(gen_dir) + "/" + std::string(commit_file) + "\"";
  const std::string depfile = std::string(filled) + "commit.d\"";
  out += "add_custom_command(OUTPUT" + outputs + "\n"
         "  COMMAND \"${CMAKE_COMMAND}\" \"-DPROJECT=${MUD_PROJECT_DIR}\" "
         "\"-DFOLDER=${CMAKE_CURRENT_BINARY_DIR}/filled\"\n"
         "    \"-DFILES=" + with_commit + "\" \"-DDEPFILE=" + depfile + " -P " + script + "\n"
         "  DEPENDS" + inputs + " " + script + "\n"
         "  DEPFILE \"" + depfile + " COMMENT \"Filling in the commit\" VERBATIM)\n"
         "add_custom_target(" + commit_target(package) + " DEPENDS" + outputs + ")\n";
  return out;
}

std::string fill_order_text(const Package& package, std::string_view gen_dir) {
  if (gen_dir.empty() || !has_commit(package)) return {};
  return "foreach(_mud_target IN LISTS MUD_TARGETS)\n"
         "  add_dependencies(${_mud_target} " + commit_target(package) + ")\n"
         "endforeach()\n";
}

} // namespace mud
