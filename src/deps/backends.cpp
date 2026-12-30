// The pure parts of the `sources` and `commands` builds. Rules: docs/contracts/backends.md.
#include "deps/backends.hpp"

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "util/cmake_text.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/text.hpp"

namespace mud::deps {
namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return out;
}

std::vector<std::string_view> segments(std::string_view path) {
  std::vector<std::string_view> out;
  std::size_t begin = 0;
  while (begin <= path.size()) {
    const std::size_t end = std::min(path.find('/', begin), path.size());
    const std::string_view part = path.substr(begin, end - begin);
    if (!part.empty() && part != ".") {
      out.push_back(part);
    }
    begin = end + 1;
  }
  return out;
}

// `*` is any run of characters and `?` any one, within one segment.
bool segment_match(std::string_view pattern, std::string_view text) {
  constexpr std::size_t none = std::string_view::npos;
  std::size_t p = 0;
  std::size_t t = 0;
  std::size_t star = none;
  std::size_t star_text = 0;
  while (t < text.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      star_text = t;
    } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[t])) {
      ++p;
      ++t;
    } else if (star != none) {
      p = star + 1;
      t = ++star_text;
    } else {
      return false;
    }
  }
  while (p < pattern.size() && pattern[p] == '*') {
    ++p;
  }
  return p == pattern.size();
}

// "." for the root, otherwise the folder without `./` or a trailing `/`.
std::string normal_folder(std::string_view folder) {
  std::string out;
  for (const std::string_view part : segments(folder)) {
    out += (out.empty() ? "" : "/") + std::string(part);
  }
  return out.empty() ? "." : out;
}

bool is_header(std::string_view path) {
  const std::size_t dot = path.rfind('.');
  if (dot == std::string_view::npos || path.find('/', dot) != std::string_view::npos) {
    return false;
  }
  const std::string_view ext = path.substr(dot);
  for (const std::string_view known : {".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp"}) {
    if (ext == known) {
      return true;
    }
  }
  return false;
}

// Whether `text` is C or C++ that begins, after its comments, with `#include`, `#ifndef`, `#if`,
// `#pragma` or `#define`, as every header does and no script, licence or makefile.
bool begins_with_directive(std::string_view text) {
  while (true) {
    const std::size_t start = text.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) {
      return false;
    }
    text.remove_prefix(start);
    const std::string_view end = text.starts_with("//") ? "\n" : text.starts_with("/*") ? "*/" : "";
    if (end.empty()) {
      break;
    }
    const std::size_t stop = text.find(end, 2);
    if (stop == std::string_view::npos) {
      return false;
    }
    text.remove_prefix(stop + end.size());
  }
  if (!text.starts_with('#')) {
    return false;
  }
  text.remove_prefix(1); // and the word at once: `# include flags` is a makefile's comment
  const std::string_view word = text.substr(0, text.find_first_of(" \t\r\n(<\""));
  return word == "include" || word == "ifndef" || word == "ifdef" || word == "if" ||
         word == "pragma" || word == "define";
}

// A header whose name has no extension, as `armadillo`, `Eigen/Dense` and `QString` have.
bool is_bare_header(const std::filesystem::path& root, const std::string& file) {
  if (std::filesystem::path(file).has_extension()) {
    return false;
  }
  const auto text = read_file(root / file);
  return text && begins_with_directive(*text);
}

bool under(std::string_view path, std::string_view folder) {
  return folder == "." || (path.size() > folder.size() && path.starts_with(folder) &&
                           path[folder.size()] == '/');
}

// The files, include folders, headers, definitions and links of one library of a `sources`
// recipe, into `layout`. `name` is the entry's, for the errors.
Result<void> expand_library(std::string_view name, const SourcesPart& part,
                            const std::vector<std::string>& include,
                            const std::vector<std::string>& header_globs,
                            const std::filesystem::path& root,
                            const std::vector<std::string>& files_on_disk, SourcesLayout& layout) {
  layout.defines = part.defines;
  layout.links = part.links;

  const auto matching = [&](const std::string& glob, std::set<std::string>& into) {
    bool any = false;
    for (const std::string& file : files_on_disk) {
      if (glob_match(glob, file)) {
        into.insert(file);
        any = true;
      }
    }
    return any;
  };
  std::set<std::string> files;
  for (const std::string& glob : part.files) {
    if (!matching(glob, files)) {
      return fail("the `sources` glob " + ticked(glob) + " of " + ticked(name) +
                      " matches no file",
                  "the globs are relative to the source folder " + root.generic_string());
    }
  }
  layout.files.assign(files.begin(), files.end());

  for (const std::string& folder : include) {
    const std::string normal = normal_folder(folder);
    const bool exists = std::any_of(files_on_disk.begin(), files_on_disk.end(),
                                    [&](const std::string& file) { return under(file, normal); });
    if (!exists) {
      return fail("the `sources` include folder " + ticked(folder) + " of " + ticked(name) +
                  " holds no file");
    }
    layout.include.push_back(normal);
  }

  std::set<std::string> headers;
  if (header_globs.empty()) {
    for (const std::string& file : files_on_disk) {
      if (std::any_of(layout.include.begin(), layout.include.end(),
                      [&](const std::string& dir) { return under(file, dir); }) &&
          (is_header(file) || is_bare_header(root, file))) {
        headers.insert(file);
      }
    }
  }
  for (const std::string& glob : header_globs) {
    if (!matching(glob, headers)) {
      return fail("the `sources` header glob " + ticked(glob) + " of " + ticked(name) +
                  " matches no file");
    }
  }
  for (const std::string& header : headers) {
    // The deepest include folder that holds it.
    const std::string* owner = nullptr;
    for (const std::string& dir : layout.include) {
      if (under(header, dir) && (owner == nullptr || *owner == "." ||
                                 (dir != "." && dir.size() > owner->size()))) {
        owner = &dir;
      }
    }
    if (owner == nullptr) {
      return fail("the header " + ticked(header) + " of " + ticked(name) +
                      " is under no `sources.include` folder",
                  "add its folder to `include`, or leave it out of `headers`");
    }
    const std::string relative = *owner == "." ? header : header.substr(owner->size() + 1);
    const std::size_t slash = relative.rfind('/');
    layout.headers.emplace_back(header,
                                slash == std::string::npos ? std::string() : relative.substr(0, slash));
  }
  return {};
}

// A `.def` file may say what its DLL is called (`LIBRARY "libusb-1.0.dll"`), and the import library
// then asks for that one: the DLL gets the name.
std::string dll_name(const std::string& library, const std::string& file) {
  return "if(WIN32)\n"
         "  file(STRINGS \"${MUD_SOURCE_ROOT}/" + cmake_escaped_item(file) +
         "\" mud_dll REGEX \"^[ \\t]*LIBRARY[ \\t]+[^ \\t]\")\n"
         "  if(mud_dll MATCHES \"LIBRARY[ \\t]+\\\"?([^\\\" \\t]+)\")\n"
         "    string(REGEX REPLACE \"[.][Dd][Ll][Ll]$\" \"\" mud_dll \"${CMAKE_MATCH_1}\")\n"
         "    set_target_properties(" + library +
         " PROPERTIES RUNTIME_OUTPUT_NAME \"${mud_dll}\")\n"
         "  endif()\n"
         "endif()\n";
}

// The CMake text of one library of a `sources` build: the target and what it installs, with a
// `.pc` file when `version` is given. `main` is empty for the entry's main library, and names it
// for another.
std::string library_cmake(const SourcesLayout& layout, std::string_view main,
                          std::string_view version) {
  const std::string& name = layout.name;
  const bool header_only = layout.files.empty();
  const std::string scope = header_only ? "INTERFACE" : "PUBLIC";
  std::string text = "\n";
  if (header_only) {
    text += "add_library(" + name + " INTERFACE)\n";
  } else {
    text += "add_library(" + name + (layout.shared ? " SHARED\n" : " STATIC\n");
    for (const std::string& file : layout.files) {
      text += "  \"${MUD_SOURCE_ROOT}/" + cmake_escaped_item(file) + "\"\n";
    }
    text += ")\n";
    for (const std::string& file : layout.files) {
      if (layout.shared && ascii_lower(file).ends_with(".def")) {
        text += dll_name(name, file);
      }
    }
  }
  if (!layout.include.empty()) {
    text += "target_include_directories(" + name + " " + scope + "\n";
    for (const std::string& dir : layout.include) {
      text += "  \"$<BUILD_INTERFACE:${MUD_SOURCE_ROOT}/" + cmake_escaped_in_expression(dir) +
              ">\"\n";
    }
    text += "  \"$<INSTALL_INTERFACE:include>\")\n";
  }
  text += cmake_definitions(name, scope, layout.defines);
  if (!main.empty() || !layout.links.empty()) {
    text += "target_link_libraries(" + name + " " + scope;
    if (!main.empty()) {
      text += " " + std::string(main);
    }
    for (const std::string& link : layout.links) {
      text += " " + link;
    }
    text += ")\n";
  }
  text += "\ninstall(TARGETS " + name +
          " EXPORT mud-targets ARCHIVE DESTINATION lib LIBRARY DESTINATION lib RUNTIME "
          "DESTINATION bin)\n";
  for (const auto& [header, folder] : layout.headers) {
    text += "install(FILES \"${MUD_SOURCE_ROOT}/" + cmake_escaped_for_install(header) +
            "\" DESTINATION \"include" +
            (folder.empty() ? "" : "/" + cmake_escaped_for_install(folder)) + "\")\n";
  }
  if (version.empty()) {
    return text;
  }

  // Its .pc file, for a project that looks the library up with pkg-config.
  std::string pc = "libdir=${prefix}/lib\nincludedir=${prefix}/include\n\nName: " + name +
                   "\nDescription: " + name + ", built by mud from its sources\nVersion: " +
                   std::string(version) + "\n";
  if (!main.empty()) {
    pc += "Requires: " + std::string(main) + "\n";
  }
  pc += "Cflags:";
  if (!layout.include.empty()) {
    pc += " -I${includedir}";
  }
  for (const std::string& define : layout.defines) {
    pc += " " + pc_word("-D" + define);
  }
  pc += "\n";
  if (!header_only) {
    pc += "Libs: -L${libdir} -l" + name + "\n";
  }
  if (!layout.links.empty()) {
    pc += "Libs.private:";
    for (const std::string& link : layout.links) {
      pc += " -l" + link;
    }
    pc += "\n";
  }
  text += "file(WRITE \"${CMAKE_CURRENT_BINARY_DIR}/" + name +
          ".pc\" \"prefix=${CMAKE_INSTALL_PREFIX}\\n" + cmake_escaped(pc) + "\")\n";
  text += "install(FILES \"${CMAKE_CURRENT_BINARY_DIR}/" + name +
          ".pc\" DESTINATION lib/pkgconfig)\n";
  return text;
}

// The arguments of the lookup that defines the targets of one of `deps`, after its name:
// `"imgui" CONFIG`, as a project of mud's looks its dependencies up.
std::string lookup_args(const LinkPlan::Find& find) {
  std::string args = cmake_quoted(find.name) + (find.module_mode ? " MODULE" : " CONFIG");
  if (!find.components.empty()) {
    args += " COMPONENTS";
    for (const std::string& component : find.components) {
      args += " " + cmake_quoted_item(component);
    }
  }
  return args;
}

} // namespace

bool glob_match(std::string_view glob, std::string_view path) {
  const std::vector<std::string_view> pattern = segments(glob);
  const std::vector<std::string_view> parts = segments(path);
  // reached[s]: the pattern so far matches the first `s` segments of the path.
  std::vector<bool> reached(parts.size() + 1, false);
  reached[0] = true;
  for (const std::string_view segment : pattern) {
    if (segment == "**") {
      for (std::size_t s = 1; s <= parts.size(); ++s) {
        reached[s] = reached[s] || reached[s - 1];
      }
      continue;
    }
    for (std::size_t s = parts.size(); s > 0; --s) {
      reached[s] = reached[s - 1] && segment_match(segment, parts[s - 1]);
    }
    reached[0] = false;
  }
  return reached[parts.size()];
}

Result<SourcesLayout> expand_sources(std::string_view name, std::string_view version,
                                     const SourcesRecipe& recipe, std::optional<Os> os,
                                     const std::filesystem::path& root,
                                     const std::vector<std::string>& files_on_disk) {
  SourcesLayout layout;
  layout.name = std::string(name);
  layout.version = std::string(version);
  layout.root = root;

  SourcesPart part = recipe.all;
  const std::string os_name = !os ? "" : std::string(to_string(*os));
  if (const auto it = recipe.platform.find(os_name); it != recipe.platform.end()) {
    const SourcesPart& extra = it->second;
    part.files.insert(part.files.end(), extra.files.begin(), extra.files.end());
    part.defines.insert(part.defines.end(), extra.defines.begin(), extra.defines.end());
    part.links.insert(part.links.end(), extra.links.begin(), extra.links.end());
  }
  // The libraries every Linux program may need and other systems have in their C library. Naming
  // one that is not needed costs nothing, and leaving out one that is fails on Linux only.
  if (os == Os::linux_os) {
    for (const std::string_view system : {"m", "pthread", "dl"}) {
      if (std::ranges::find(part.links, system) == part.links.end()) {
        part.links.emplace_back(system);
      }
    }
  }
  // Where nearly every library has its public headers.
  std::vector<std::string> include = recipe.include;
  if (include.empty()) {
    const bool folder = std::ranges::any_of(
        files_on_disk, [](const std::string& file) { return under(file, "include"); });
    include.emplace_back(folder ? "include" : ".");
  }
  if (auto expanded = expand_library(name, part, include, recipe.headers, root, files_on_disk,
                                     layout);
      !expanded) {
    return std::unexpected(expanded.error());
  }
  for (const auto& [library_name, library] : recipe.libraries) {
    if (ascii_lower(library_name) == ascii_lower(name)) {
      return fail("the `sources` library " + ticked(library_name) + " of " + ticked(name) +
                      " has the name of its main library",
                  "give it another name in `sources.libraries`");
    }
    SourcesLayout extra;
    extra.name = library_name;
    extra.root = root;
    if (auto expanded = expand_library(name, library.all, library.include, library.headers,
                                       root, files_on_disk, extra);
        !expanded) {
      return std::unexpected(expanded.error());
    }
    layout.libraries.push_back(std::move(extra));
  }
  return layout;
}

std::string sources_cmakelists(const SourcesLayout& layout) {
  const std::string& name = layout.name;
  const std::string root = layout.root.generic_string();
  std::string text = "# Generated by mud for " + name +
                     " (docs/contracts/backends.md). Do not edit: changes are overwritten.\n";
  text += "cmake_minimum_required(VERSION 3.28)\n";
  text += "project(" + name + " LANGUAGES C CXX)\n";
  text += "set(MUD_SOURCE_ROOT " + cmake_quoted(root) + ")\n";
  for (const LinkPlan::Find& find : layout.finds) {
    text += "find_package(" + lookup_args(find) + " REQUIRED)\n";
  }
  // An entry of several libraries says how they depend on each other in .pc files as well
  // (backends.md, "More libraries").
  const std::string version =
      layout.libraries.empty() ? std::string() : layout.version.empty() ? "0" : layout.version;
  text += library_cmake(layout, "", version);
  if (!layout.dep_targets.empty()) {
    text += "target_link_libraries(" + name + (layout.files.empty() ? " INTERFACE" : " PUBLIC");
    for (const std::string& target : layout.dep_targets) {
      text += " " + cmake_quoted_item(target);
    }
    text += ")\n";
  }
  for (const SourcesLayout& library : layout.libraries) {
    text += library_cmake(library, name, version);
  }
  const std::string config_dir = "lib/cmake/" + name;
  text += "install(EXPORT mud-targets NAMESPACE " + name + ":: DESTINATION " + config_dir +
          " FILE " + name + "-targets.cmake)\n";
  // The config file looks `deps` up before it names their targets.
  std::string config;
  if (!layout.finds.empty()) {
    config += "include(CMakeFindDependencyMacro)\n";
  }
  for (const LinkPlan::Find& find : layout.finds) {
    config += "find_dependency(" + lookup_args(find) + ")\n";
  }
  config += "include(\"${CMAKE_CURRENT_LIST_DIR}/" + name + "-targets.cmake\")\n";
  text += "file(WRITE \"${CMAKE_CURRENT_BINARY_DIR}/" + name + "-config.cmake\"\n  " +
          cmake_quoted(config) + ")\n";
  text += "install(FILES \"${CMAKE_CURRENT_BINARY_DIR}/" + name + "-config.cmake\"";
  if (!layout.version.empty()) {
    text += "\n  \"${CMAKE_CURRENT_BINARY_DIR}/" + name + "-config-version.cmake\"";
  }
  text += " DESTINATION " + config_dir + ")\n";
  if (!layout.version.empty()) {
    text += "include(CMakePackageConfigHelpers)\n";
    text += "write_basic_package_version_file(\"${CMAKE_CURRENT_BINARY_DIR}/" + name +
            "-config-version.cmake\" VERSION " + layout.version +
            " COMPATIBILITY AnyNewerVersion)\n";
  }
  return text;
}

namespace {

std::string spaced(const std::vector<std::string>& words) {
  std::string out;
  for (const std::string& word : words) {
    out += (out.empty() ? "" : " ") + word;
  }
  return out;
}

// backends.md, "Flags", for cl and clang-cl.
CompilerFlags msvc_flags(const Profile& profile, const std::string& standard) {
  std::vector<std::string> common;
  // CMake's flags for the build type, with /Z7 for /Zi: the debug information, when it is asked
  // for, goes into each object and so into the library, and compiles that run at the same time
  // share no PDB file.
  if (profile.build_type == "Debug") {
    common = {"/Z7", "/Ob0", "/Od", "/RTC1"};
  } else if (profile.build_type == "Release") {
    common = {"/O2", "/Ob2", "/DNDEBUG"};
  } else if (profile.build_type == "RelWithDebInfo") {
    common = {"/Z7", "/O2", "/Ob1", "/DNDEBUG"};
  } else if (profile.build_type == "MinSizeRel") {
    common = {"/O1", "/Ob1", "/DNDEBUG"};
  }
  if (profile.debug_info == false) {
    std::erase(common, "/Z7");
  }
  if (profile.msvc_runtime) {
    common.push_back("/" + *profile.msvc_runtime);
  }
  if (!profile.sanitizers.empty()) {
    std::vector<std::string> sorted = profile.sanitizers;
    std::sort(sorted.begin(), sorted.end());
    std::string flag = "/fsanitize=";
    for (const std::string& sanitizer : sorted) {
      flag += (flag.ends_with('=') ? "" : ",") + sanitizer;
    }
    common.push_back(flag);
  }
  CompilerFlags flags;
  flags.cflags = spaced(common);
  common.emplace_back("/EHsc");
  if (!standard.empty()) {
    common.push_back(standard);
  }
  flags.cxxflags = spaced(common);
  return flags;
}

// `words` for a shell, a makefile or Meson to take apart again.
std::string quoted(const std::vector<std::string>& words) {
  std::string out;
  for (const std::string& word : words) {
    out += out.empty() ? "" : " ";
    if (!word.empty() && word.find_first_of(" \t'\"\\$`&|;<>()*?[]#~") == std::string::npos) {
      out += word;
      continue;
    }
    out += '\'';
    for (const char c : word) {
      out += c == '\'' ? std::string("'\\''") : std::string(1, c);
    }
    out += '\'';
  }
  return out;
}

// The flags of the build type as CMake has them for the target, whose toolchain file may set its
// own.
CompilerFlags target_flags(const Profile& profile, const std::string& standard, bool shared) {
  const TargetCommands& commands = profile.compiler.target->commands;
  std::string type = profile.build_type;
  std::ranges::transform(type, type.begin(), [](char c) {
    return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
  });
  const auto flags_of = [&](const std::string& language) {
    std::vector<std::string> flags;
    if (const auto known = commands.build_types.find(language + type);
        known != commands.build_types.end()) {
      flags = known->second;
    }
    if (profile.debug_info == false) {
      std::erase(flags, "-g");
    }
    if (profile.compiler.target->shared_libraries) {
      flags.emplace_back("-fPIC");
    }
    return flags;
  };
  CompilerFlags flags;
  flags.cflags = quoted(flags_of("C_"));
  std::vector<std::string> cxx = flags_of("CXX_");
  if (!standard.empty() && std::ranges::none_of(commands.cxx, [](const std::string& flag) {
        return flag.starts_with("-std=");
      })) {
    cxx.push_back(standard);
  }
  flags.cxxflags = quoted(cxx);
  flags.ldflags = quoted(shared ? commands.link_shared : commands.link_program);
  return flags;
}

// The configure command of a recipe whose build system mud knows.
struct Configure {
  BuildSystem system = BuildSystem::other;
  std::size_t at = 0;
};
Configure configure_of(const CommandsRecipe& recipe) {
  for (std::size_t i = 0; i < recipe.configure.size(); ++i) {
    const CommandsRecipe::Command& words = recipe.configure[i];
    if (words.size() >= 2 && words[0] == "sh" && words[1] == "{source}/configure") {
      return {BuildSystem::autoconf, i};
    }
    if (words.size() >= 2 && words[0] == "meson" && words[1] == "setup") {
      return {BuildSystem::meson, i};
    }
  }
  return {};
}

// A string, or a list of them, as Meson's cross file has it.
std::string meson_text(std::string_view text) {
  std::string out = "'";
  for (const char c : text) {
    out += c == '\'' || c == '\\' ? std::string{'\\', c} : std::string(1, c);
  }
  return out + "'";
}
std::string meson_list(const std::vector<std::string>& words) {
  std::string out;
  for (const std::string& word : words) {
    out += (out.empty() ? "" : ", ") + meson_text(word);
  }
  return "[" + out + "]";
}

// The words of flags that quoted() put together, or that name folders in double quotes.
std::vector<std::string> unquoted(std::string_view text) {
  std::vector<std::string> out;
  std::string word;
  bool open = false;
  char quote = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (quote == 0 && c == '\\' && i + 1 < text.size()) {
      word += text[++i];
      open = true;
    } else if (quote == 0 && (c == '\'' || c == '"')) {
      quote = c;
      open = true;
    } else if (quote != 0 && c == quote) {
      quote = 0;
    } else if (quote == 0 && c == ' ') {
      if (open) out.push_back(std::exchange(word, {}));
      open = false;
    } else {
      word += c;
      open = true;
    }
  }
  if (open) out.push_back(word);
  return out;
}

std::string meson_cross_file(const Profile& profile, const CompilerFlags& flags,
                             const std::string& ldflags,
                             const std::filesystem::path& pkg_config) {
  const ToolchainTarget& target = *profile.compiler.target;
  const TargetCommands& commands = target.commands;
  // Meson's names of the systems and processors are its own list, in lower case.
  const std::string& processor = commands.processor;
  const std::string family = processor == "arm64"           ? "aarch64"
                             : processor.starts_with("arm") ? "arm"
                             : processor == "i686" || processor == "i386" ? "x86"
                             : processor == "powerpc64" || processor == "powerpc64le" ||
                                     processor == "ppc64le"
                                 ? "ppc64"
                                 : ascii_lower(processor);
  std::string text = "# Written by mud for " + target.name + ".\n[binaries]\n";
  const auto line = [&](std::string_view name, const std::string& value) {
    text += std::string(name) + " = " + value + "\n";
  };
  line("c", meson_text(profile.compiler.cc.generic_string()));
  line("cpp", meson_text(profile.compiler.cxx.generic_string()));
  for (const auto& [name, tool] :
       {std::pair{"ar", "AR"}, std::pair{"ranlib", "RANLIB"}, std::pair{"nm", "NM"},
        std::pair{"strip", "STRIP"}, std::pair{"objcopy", "OBJCOPY"},
        std::pair{"objdump", "OBJDUMP"}, std::pair{"readelf", "READELF"}}) {
    if (const auto path = commands.tools.find(tool); path != commands.tools.end()) {
      line(name, meson_text(path->second));
    }
  }
  line("pkg-config", meson_text(pkg_config.generic_string()));
  if (!target.emulator.empty()) {
    line("exe_wrapper", meson_list(target.emulator));
  }
  const auto with = [](std::vector<std::string> words, std::string_view more) {
    for (std::string& word : unquoted(more)) {
      words.push_back(std::move(word));
    }
    return words;
  };
  text += "\n[built-in options]\n";
  line("c_args", meson_list(with(commands.cc, flags.cflags)));
  line("cpp_args", meson_list(with(commands.cxx, flags.cxxflags)));
  line("c_link_args", meson_list(with(commands.cc, ldflags)));
  line("cpp_link_args", meson_list(with(commands.cxx, ldflags)));
  text += "\n[properties]\nneeds_exe_wrapper = true\n\n[host_machine]\n";
  line("system", meson_text(ascii_lower(target.system)));
  line("cpu_family", meson_text(family));
  line("cpu", meson_text(family));
  line("endian", meson_text(commands.big_endian ? "big" : "little"));
  return text;
}

} // namespace

BuildSystem build_system(const CommandsRecipe& recipe) { return configure_of(recipe).system; }

bool made_by_autoconf(std::string_view script) {
  // Its first lines say so. ncurses is made by a version that leaves out the GNU, and 2.13 had other
  // words.
  script = script.substr(0, 2000);
  return std::ranges::any_of(
      std::initializer_list<std::string_view>{"Generated by GNU Autoconf ", "Generated by Autoconf ",
                                              "Generated automatically using autoconf "},
      [&](std::string_view words) { return script.find(words) != std::string_view::npos; });
}

CommandsRecipe with_arguments(CommandsRecipe recipe, const std::vector<std::string>& args,
                              bool shared) {
  const Configure configure = configure_of(recipe);
  if (configure.system == BuildSystem::other) {
    return recipe;
  }
  CommandsRecipe::Command& words = recipe.configure[configure.at];
  if (shared && configure.system == BuildSystem::autoconf) {
    std::erase(words, "--disable-shared");
    std::erase(words, "--enable-static");
    words.insert(words.end(), {"--enable-shared", "--disable-static"});
  } else if (shared) {
    std::erase_if(words, [](const std::string& word) {
      return word.starts_with("--default-library=");
    });
    words.emplace_back("--default-library=shared");
  }
  words.insert(words.end(), args.begin(), args.end());
  return recipe;
}

Aim aim(BuildSystem system, const Profile& profile, const CompilerFlags& flags,
        const std::string& ldflags, const std::filesystem::path& cross_file,
        const std::filesystem::path& pkg_config) {
  const ToolchainTarget& target = *profile.compiler.target;
  const TargetCommands& commands = target.commands;
  Aim out;
  // With the compiler, and not in CFLAGS: a configure script preprocesses without those, and
  // libtool leaves out of them what it does not know.
  const auto command = [](const std::filesystem::path& compiler,
                          const std::vector<std::string>& given) {
    std::vector<std::string> words = {compiler.generic_string()};
    words.insert(words.end(), given.begin(), given.end());
    return quoted(words);
  };
  out.environment["CC"] = command(profile.compiler.cc, commands.cc);
  out.environment["CXX"] = command(profile.compiler.cxx, commands.cxx);
  for (const auto& [tool, path] : commands.tools) {
    if (tool != "LINKER") {
      out.environment[tool] = quoted({path});
    } else if (target.shared_libraries) {
      out.environment["LD"] = quoted({path});
    }
  }
  // The programs that a build makes to run itself, by the names that configure scripts and Meson have
  // for their compiler.
  if (commands.crosses && !commands.own_cc.empty()) {
    out.environment["CC_FOR_BUILD"] = out.environment["BUILD_CC"] = quoted(commands.own_cc);
    out.environment["CXX_FOR_BUILD"] = quoted(commands.own_cxx);
  }
  std::string text;
  if (commands.crosses && system == BuildSystem::autoconf) {
    out.args.push_back("--host=" + commands.triple);
    // Without it, or when both are one, the script finds out by running a program.
    if (!commands.own_triple.empty() && commands.own_triple != commands.triple) {
      out.args.push_back("--build=" + commands.own_triple);
    }
  } else if (commands.crosses && system == BuildSystem::meson) {
    out.cross_file = meson_cross_file(profile, flags, ldflags, pkg_config);
    out.args.push_back("--cross-file=" + cross_file.generic_string());
    text = meson_cross_file(profile, flags, flags.ldflags, {});
  }
  for (const auto& [name, value] : out.environment) {
    text += name + "=" + value + "\n";
  }
  if (system == BuildSystem::autoconf) {
    text += quoted(out.args) + "\n";
  }
  text += flags.cflags + "\n" + flags.cxxflags + "\n" + flags.ldflags + "\n" +
          quoted(target.emulator) + "\n" + (commands.crosses ? commands.own_id : "") + "\n";
  out.identity = std::move(text);
  return out;
}

bool wants_to_run(std::string_view output) {
  return std::ranges::any_of(
      std::initializer_list<std::string_view>{
          "cannot run test program while cross compiling", "cannot run C compiled programs",
          "cannot run C++ compiled programs", "an not run test applications in this cross environment"},
      [&](std::string_view words) { return output.find(words) != std::string_view::npos; });
}

std::string emulated_compiler(const std::string& command, const std::vector<std::string>& emulator) {
  return "#!/bin/sh\n"
         "# Written by mud: the compiler, and an emulator before each test program it makes.\n" +
         command + " \"$@\" || exit\n"
         "out=\n"
         "for word; do\n"
         "  if [ \"$out\" = -o ]; then out=$word; fi\n"
         "  case $word in\n"
         "    -c | -S | -E | -shared | -dynamiclib | -bundle) exit 0 ;;\n"
         "    -o) out=-o ;;\n"
         "  esac\n"
         "done\n"
         "case $out in\n"
         "  conftest | conftest.exe | ./conftest) ;;\n"
         "  *) exit 0 ;;\n"
         "esac\n"
         "mv \"$out\" \"$out.mud\" || exit\n"
         "printf '#!/bin/sh\\nexec %s \"%s\" \"$@\"\\n' " +
         quoted({quoted(emulator)}) +
         " \"$PWD/$out.mud\" > \"$out\"\n"
         "chmod +x \"$out\"\n";
}

std::string run_path_flags(const std::vector<std::filesystem::path>& folders) {
  std::vector<std::string> flags;
  for (const std::filesystem::path& folder : folders) {
    flags.push_back("-Wl,-rpath," + folder.string());
  }
  return quoted(flags);
}

std::string with_optional_pdb(std::string_view script) {
  constexpr std::string_view call = "file(INSTALL ";
  std::string out;
  while (true) {
    const std::size_t begin = script.find(call);
    // CMake writes the files last, each in quotes: on the line of the call, or one on a line.
    const std::size_t files = script.find(" FILES", begin);
    // Ends of lines as the system has them. A `)` in the name of a file ends none.
    const std::size_t end = std::min(script.find(")\n", files), script.find(")\r\n", files));
    if (begin == std::string_view::npos || files == std::string_view::npos ||
        end == std::string_view::npos) {
      return out + std::string(script);
    }
    const bool required = script.substr(begin, files - begin).find(" OPTIONAL") == std::string_view::npos;
    const bool pdb = script.substr(files, end - files).find(".pdb\"") != std::string_view::npos;
    out += script.substr(0, files);
    if (required && pdb) {
      out += " OPTIONAL";
    }
    out += script.substr(files, end - files);
    script.remove_prefix(end);
  }
}

CompilerFlags profile_flags(const Profile& profile, const std::string& standard, bool shared) {
  if (profile.compiler.frontend == "msvc") {
    return msvc_flags(profile, standard);
  }
  if (profile.compiler.target) {
    return target_flags(profile, standard, shared);
  }
  std::vector<std::string> common;
  if (profile.build_type == "Debug") {
    common = {"-g"};
  } else if (profile.build_type == "Release") {
    common = {"-O3", "-DNDEBUG"};
  } else if (profile.build_type == "RelWithDebInfo") {
    common = {"-O2", "-g", "-DNDEBUG"};
  } else if (profile.build_type == "MinSizeRel") {
    common = {"-Os", "-DNDEBUG"};
  }
  if (profile.debug_info == false) {
    std::erase(common, "-g");
  }
  common.emplace_back("-fPIC");
  std::vector<std::string> link;
  if (!profile.sanitizers.empty()) {
    std::vector<std::string> sorted = profile.sanitizers;
    std::sort(sorted.begin(), sorted.end());
    std::string flag = "-fsanitize=";
    for (const std::string& sanitizer : sorted) {
      flag += (flag.ends_with('=') ? "" : ",") + sanitizer;
    }
    common.push_back(flag);
    link.push_back(flag);
  }
  if (profile.os == Os::macos) {
    std::vector<std::string> mac;
    if (!profile.compiler.sysroot.empty()) {
      mac.insert(mac.end(), {"-isysroot", profile.compiler.sysroot.generic_string()});
    }
    if (profile.macos_deployment_target) {
      mac.push_back("-mmacosx-version-min=" + *profile.macos_deployment_target);
    }
    common.insert(common.end(), mac.begin(), mac.end());
    link.insert(link.end(), mac.begin(), mac.end());
  }
  CompilerFlags flags;
  flags.cflags = spaced(common);
  flags.cxxflags = flags.cflags + (standard.empty() ? "" : " " + standard);
  flags.ldflags = spaced(link);
  return flags;
}

std::string command_path(std::string path, std::string_view program, Os os) {
  if (os != Os::windows) {
    return path;
  }
  const std::string name = ascii_lower(program);
  const bool for_cmd = name == "cmd" || name.ends_with(".bat") || name.ends_with(".cmd");
  std::replace(path.begin(), path.end(), for_cmd ? '/' : '\\', for_cmd ? '\\' : '/');
  return path;
}

Result<std::vector<std::string>> expand_command(const CommandsRecipe::Command& command,
                                                const std::map<std::string, std::string>& values) {
  std::vector<std::string> out;
  for (const std::string& argument : command) {
    auto expanded = expand_placeholders(argument, values);
    if (!expanded) {
      return std::unexpected(expanded.error());
    }
    out.push_back(std::move(*expanded));
  }
  return out;
}

namespace {

// What installs a program on each system, where it is not a package of the program's own name.
struct ToolPackage {
  std::string_view program;
  PackageNames packages; // of Linux distributions; an empty name is the program's own
  std::string_view brew;
  std::string_view windows; // the whole help on Windows
};

constexpr ToolPackage tool_packages[] = {
    {"flex", {}, "",
     "install WinFlexBison: winget install WinFlexBison.win_flex_bison, or choco install "
     "winflexbison3, then open a new terminal so that it is on PATH (CMake's FindFLEX and "
     "FindBISON look for its win_flex and win_bison)"},
    {"bison", {}, "",
     "install WinFlexBison: winget install WinFlexBison.win_flex_bison, or choco install "
     "winflexbison3, then open a new terminal so that it is on PATH (CMake's FindFLEX and "
     "FindBISON look for its win_flex and win_bison)"},
    {"nasm", {}, "",
     "install NASM: winget install NASM.NASM, or choco install nasm, and put its folder "
     "(C:\\Program Files\\NASM) on PATH"},
    {"gperf", {}, "", "install gperf: choco install gperf, then open a new terminal"},
    {"msgfmt", {"gettext", "gettext", "gettext-tools", "gettext", "gettext-dev"}, "gettext",
     "install gettext: winget install mlocati.GetText, then open a new terminal"},
    {"git", {}, "", "install Git: winget install Git.Git, then open a new terminal"},
    {"perl", {}, "",
     "install Strawberry Perl: winget install StrawberryPerl.StrawberryPerl, then open a new "
     "terminal so that it is on PATH"},
    {"doxygen", {}, "",
     "install Doxygen: winget install DimitriVanHeesch.Doxygen, then open a new terminal"},
    {"hg", {"mercurial", "mercurial", "mercurial", "mercurial", "mercurial"}, "mercurial", ""},
    {"svn", {"subversion", "subversion", "subversion", "subversion", "subversion"},
     "subversion", ""},
    {"java",
     {"default-jdk", "java-devel", "java-devel", "jdk-openjdk", "openjdk21"},
     "openjdk", ""},
    {"tclsh", {"tcl", "tcl", "tcl", "tcl", "tcl"}, "tcl-tk", ""},
    {"wish", {"tk", "tk", "tk", "tk", "tk"}, "tcl-tk", ""},
    {"icotool", {"icoutils", "icoutils", "icoutils", "icoutils", "icoutils"}, "icoutils", ""},
    {"pkg-config",
     {"pkg-config", "pkgconf-pkg-config", "pkgconf-pkg-config", "pkgconf", "pkgconf"},
     "pkgconf", ""},
    {"autoreconf", {"autoconf", "autoconf", "autoconf", "autoconf", "autoconf"}, "autoconf", ""},
    {"python3", {"", "", "", "python", ""}, "", ""},
    {"python", {}, "",
     "install Python from https://www.python.org/downloads/windows, or with choco install python, "
     "then open a new terminal so that it is on PATH"},
    {"python3-dev", {"", "python3-devel", "python3-devel", "python", ""}, "", ""},
};

// The programs the Xcode command line tools put in /usr/bin, which a configure finds on macOS.
constexpr std::string_view xcode_tools[] = {"bison", "flex", "gperf", "m4",    "make",
                                            "git",   "perl", "patch", "tclsh", "wish", "python3"};

} // namespace

std::string meson_needed(std::string_view meson_build) {
  // A comment's text is not read: "# meson_version: ..." of a file being changed.
  std::string text;
  for (const std::string_view line : lines_of(meson_build)) {
    text.append(line.substr(0, line.find('#'))).append("\n");
  }
  const std::size_t key = text.find("meson_version");
  const std::size_t least = key == std::string::npos ? key : text.find(">=", key);
  // In the value itself, which is a string or a list of them.
  if (least == std::string::npos || text.find('\n', key) < least) return {};
  const std::size_t begin = text.find_first_not_of(' ', least + 2);
  if (begin == std::string::npos) return {};
  return text.substr(begin, text.find_first_not_of("0123456789.", begin) - begin);
}

std::string new_meson_help(std::string_view at_least, Os os, std::string_view os_release,
                           bool installed) {
  if (os == Os::macos) return "brew install meson, or brew upgrade meson";
  if (const std::string command = install_command(distribution_of(os_release), "meson");
      os == Os::linux_os && !installed && !command.empty()) {
    return command + "; if that is older than " + std::string(at_least) +
           ", pipx install meson, then open a new terminal so that it is on PATH";
  }
  return "install Meson " + std::string(at_least) + " or newer, for example with pipx install "
         "meson" + (os == Os::windows ? "" : " (a distribution's package may be older)") +
         ", then open a new terminal so that it is on PATH";
}

std::string tool_install_help(std::string_view tool, Os os, std::string_view os_release,
                              std::string_view from_machine) {
  const std::string name(tool);
  const ToolPackage* known = nullptr;
  for (const ToolPackage& package : tool_packages) {
    if (package.program == tool) known = &package;
  }
  if (os == Os::macos) {
    const bool xcode = std::ranges::find(xcode_tools, tool) != std::end(xcode_tools);
    const bool named = known != nullptr && !known->brew.empty();
    const std::string brew = "brew install " + (named ? std::string(known->brew) : name);
    if (from_machine.empty()) {
      return "install it, for example with `" + brew + "`" +
             (xcode ? ", or the Xcode command line tools: xcode-select --install" : "");
    }
    if (xcode) {
      return "install the Xcode command line tools, which put it in /usr/bin: xcode-select "
             "--install (builds see only /usr/bin and /bin: a copy from Homebrew is used only "
             "with " + std::string(from_machine) + " under [cmake])";
    }
    return "install it with `" + brew + "`, and add " + std::string(from_machine) +
           " under [cmake]: builds see only /usr/bin and /bin";
  }
  if (os == Os::windows) {
    if (known != nullptr && !known->windows.empty()) {
      return std::string(known->windows);
    }
    if (name == "nmake" || name == "cl" || name == "lib" || name == "msbuild") {
      return "it comes with Visual Studio's C++ tools: open the Visual Studio Installer, choose "
             "Modify, and add the workload `Desktop development with C++`";
    }
    // A recipe written for Unix: what it needs is a recipe of its own for Windows.
    for (const std::string_view unix_tool :
         {"sh", "bash", "make", "gmake", "autoconf", "autoreconf", "automake", "libtool", "m4"}) {
      if (name == unix_tool) {
        return ticked(name) + " is a Unix tool, so this recipe is not one for Windows: give the "
               "library a `commands` recipe for Windows in its `windows` table (mud help recipes)";
      }
    }
    return "install " + ticked(name) + " (winget search " + name + " or choco search " + name +
           " finds a package) and put it on PATH";
  }
  const Distribution distribution = distribution_of(os_release);
  const std::string_view package =
      known != nullptr ? name_in(known->packages, distribution) : std::string_view();
  std::string help = install_command(distribution, package.empty() ? tool : package);
  if (help.empty()) {
    help = "install " + ticked(name) + " with your system's package manager";
  }
  if (!from_machine.empty()) {
    help += "; if this machine has it outside /usr/bin and /bin, add " +
            std::string(from_machine) + " under [cmake]";
  }
  return help;
}

std::string dependency_tool_help(std::string_view tool, Os os, std::string_view os_release) {
  if (os != Os::macos) {
    return tool_install_help(tool, os, os_release, "");
  }
  if (std::ranges::find(xcode_tools, tool) != std::end(xcode_tools)) {
    return "install the Xcode command line tools, which put it in /usr/bin: xcode-select "
           "--install";
  }
  return "switch off what needs it with `options`: a dependency's build sees only the programs of "
         "/usr/bin and /bin, which has none of Homebrew's";
}

} // namespace mud::deps
