// An open build: a project with no mud.toml, or whose from-machine is "*", built as CMake builds
// it on this machine. The hook only logs there (interception.md, "An open configure"), so what
// each lookup found is read from what CMake itself records: the packages it found, its cache and
// its configure log. Rules: docs/contracts/wrapped.md, "Open and isolated builds".
#include <algorithm>
#include <cctype>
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

#include "deps/downloads.hpp"
#include "driver/driver.hpp"
#include "gen/gen.hpp"
#include "intercept/intercept.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/text.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr Os this_os() {
#if defined(__APPLE__)
  return Os::macos;
#elif defined(_WIN32)
  return Os::windows;
#else
  return Os::linux_os;
#endif
}

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

fs::path real_path(const fs::path& path) {
  std::error_code error;
  fs::path result = fs::weakly_canonical(path, error);
  return (error ? path : result).lexically_normal();
}

// `path` relative to `root` when inside it, with '/'; else nothing.
std::optional<std::string> inside(const fs::path& root, const fs::path& path) {
  const std::string text = path.lexically_relative(root).generic_string();
  if (text.empty() || text == "." || text.starts_with("..")) return std::nullopt;
  return text;
}

bool under(const fs::path& root, const fs::path& path) {
  return path == root || inside(root, path).has_value();
}

bool has_component(const fs::path& path, std::string_view name) {
  return std::ranges::any_of(path, [&](const fs::path& part) { return part == name; });
}

// The install prefix of a found file or folder: what comes before its lib, include or share.
std::string prefix_of(const fs::path& path) {
  fs::path prefix;
  for (const fs::path& part : path) {
    for (const char* stop : {"lib", "lib64", "include", "share", "Frameworks", "bin", "cmake"}) {
      if (part == stop && !prefix.empty() && prefix != prefix.root_path()) {
        return prefix.generic_string();
      }
    }
    prefix /= part;
  }
  return path.generic_string();
}

// Name -> value of every entry of a CMakeCache.txt.
std::map<std::string, std::string, std::less<>> cache_entries(const fs::path& build_dir) {
  std::map<std::string, std::string, std::less<>> entries;
  const std::string text = read_file(build_dir / "CMakeCache.txt").value_or("");
  for (const std::string_view line : lines_of(text)) {
    if (line.empty() || line.starts_with('#') || line.starts_with("//")) continue;
    const std::size_t colon = line.find(':');
    const std::size_t equals = colon == std::string_view::npos ? colon : line.find('=', colon);
    if (equals == std::string_view::npos) continue;
    entries.emplace(line.substr(0, colon), line.substr(equals + 1));
  }
  return entries;
}

// Where CMake found a package: its config file's folder, or the first file or folder its Find
// module reported (FIND_PACKAGE_MESSAGE_DETAILS_<Name>, "[/usr/lib/libz.so][/usr/include]...").
std::string found_at(const std::map<std::string, std::string, std::less<>>& cache,
                     const std::string& name) {
  if (const auto dir = cache.find(name + "_DIR");
      dir != cache.end() && fs::path(dir->second).is_absolute()) {
    return dir->second;
  }
  const auto details = cache.find("FIND_PACKAGE_MESSAGE_DETAILS_" + name);
  if (details == cache.end()) return {};
  std::string_view rest = details->second;
  while (rest.starts_with('[')) {
    const std::size_t close = rest.find(']');
    if (close == std::string_view::npos) break;
    // A list: its first item.
    std::string_view item = rest.substr(1, close - 1);
    item = item.substr(0, item.find(';'));
    if (fs::path(item).is_absolute()) return std::string(item);
    rest.remove_prefix(close + 1);
  }
  return {};
}

// The Find modules of the project at `source` that answer a lookup without searching for
// anything themselves: a project that builds a library itself has one, for its own find_package(<name>) calls
// (fineftp-server's only sets fineftp_FOUND). What it found is the project's. A project has
// thousands of files and a configure hundreds of lookups, so its folders are gone through once, at
// the first question, and each module is read once.
class ModulesThatLookForNothing {
public:
  explicit ModulesThatLookForNothing(fs::path source) : source_(std::move(source)) {}

  // The one for `name`, or empty.
  const std::string& of(const std::string& name) {
    if (!listed_) {
      for (const fs::path& file : project_cmake_files(source_)) {
        const std::string base = lowered(file.filename().string());
        if (base.starts_with("find") && base.ends_with(".cmake")) files_[base].push_back(file);
      }
      listed_ = true;
    }
    const std::string wanted = "find" + lowered(name) + ".cmake";
    const auto [answer, added] = answers_.try_emplace(wanted);
    if (added) {
      if (const auto files = files_.find(wanted); files != files_.end()) {
        const auto file = std::ranges::find_if(files->second, looks_for_nothing);
        if (file != files->second.end()) answer->second = file->generic_string();
      }
    }
    return answer->second;
  }

private:
  static bool looks_for_nothing(const fs::path& file) {
    const std::string written = read_file(file).value_or("");
    std::string text; // without its comments
    for (const std::string_view line : lines_of(written)) {
      text += lowered(line.substr(0, line.find('#'))) + '\n';
    }
    // The commands it calls: each name before a parenthesis. What it asks find_package and FetchContent
    // for has lookups of its own (vcpkg-tool's FindLibCURL.cmake asks for CURL).
    for (std::size_t open = text.find('('); open != std::string::npos; open = text.find('(', open + 1)) {
      const std::size_t end = text.find_last_not_of(" \t\n\r", open == 0 ? 0 : open - 1) + 1;
      std::size_t start = end;
      while (start > 0 && (std::isalnum(static_cast<unsigned char>(text[start - 1])) || text[start - 1] == '_')) {
        --start;
      }
      const std::string_view command = std::string_view(text).substr(start, end - start);
      std::string_view argument = std::string_view(text).substr(open + 1);
      argument.remove_prefix(std::min(argument.find_first_not_of(" \t\n\r"), argument.size()));
      if (command == "find_package" || command == "find_package_handle_standard_args" ||
          (command == "include" && (argument.starts_with("fetchcontent") ||
                                    argument.starts_with("findpackagehandlestandardargs")))) {
        continue;
      }
      if (command.find("find_") != std::string_view::npos || command.find("pkg_") != std::string_view::npos ||
          command == "include" || command == "execute_process") {
        return false;
      }
    }
    return true;
  }

  fs::path source_;
  bool listed_ = false;
  std::map<std::string, std::vector<fs::path>> files_; // by file name in lower case
  std::map<std::string, std::string> answers_;
};

bool allowlisted(const std::vector<std::string>& names, const std::string& name) {
  return std::ranges::any_of(names,
                             [&](const std::string& n) { return lowered(n) == lowered(name); });
}

// The scalar of a `key: "value"` line of the configure log, or nothing when it is not a string.
std::optional<std::string> quoted(std::string_view text) {
  if (text.size() < 2 || !text.starts_with('"') || !text.ends_with('"')) return std::nullopt;
  text = text.substr(1, text.size() - 2);
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 1 < text.size()) ++i;
    out += text[i];
  }
  return out;
}

} // namespace

namespace {

// Whether `file` is one of the CMake files of the project in `root` itself: mud's own, and what is
// built there, are in its .mud.
bool own_file(const fs::path& root, const fs::path& file) {
  const auto relative = root.empty() ? std::nullopt : inside(root, real_path(file));
  return relative && !relative->starts_with(std::string(names::project_dir) + "/");
}

} // namespace

fs::path project_source(const fs::path& home) {
  const fs::path real = home.empty() ? home : real_path(home);
  // <project>/.mud/gen, or in .mud/host or .mud/targets/<name>: mud wrote its CMakeLists.txt.
  if (real.filename() == "gen") {
    for (fs::path folder = real; folder.has_relative_path(); folder = folder.parent_path()) {
      if (folder.filename() == names::project_dir) return folder.parent_path();
    }
  }
  return real;
}

std::vector<LoggedFind> logged_finds(std::string_view configure_log, const fs::path& project) {
  std::vector<LoggedFind> finds;
  LoggedFind find;
  bool is_find = false;
  std::vector<std::string> frames;
  std::string section; // the list that is being read
  const auto finish = [&] {
    if (is_find && !find.variable.empty() && !frames.empty()) {
      // The command stands in a file CMake names relative to the source folder: the project's.
      // One on the way of a find_package is that lookup's business. The hook's own frames come
      // first where it looks in the dependencies' folders before the rest.
      const std::string own = *std::ranges::find_if(frames, [&](const std::string& frame) {
        return frame.find("mud-hook") == std::string::npos || &frame == &frames.back();
      });
      const bool nested = std::ranges::any_of(
          frames, [](const std::string& f) { return f.ends_with(" (find_package)"); });
      if (!nested && (fs::path(own).has_root_directory() ? own_file(project, own)
                                                         : !own.starts_with(".."))) {
        const auto same = std::ranges::find(finds, find.variable, &LoggedFind::variable);
        if (same == finds.end()) {
          finds.push_back(find);
        } else {
          *same = find; // looked up again: what it found then
        }
      }
    }
    find = {};
    frames.clear();
    section.clear();
    is_find = false;
  };
  for (const std::string_view line : lines_of(configure_log)) {
    if (line == "  -") {
      finish();
      continue;
    }
    if (line.starts_with("      - ")) {
      if (section != "backtrace" && section != "names") continue;
      if (auto item = quoted(line.substr(8))) {
        (section == "backtrace" ? frames : find.names).push_back(std::move(*item));
      }
      continue;
    }
    if (!line.starts_with("    ") || line.starts_with("     ")) continue;
    const std::size_t colon = line.find(':');
    if (colon == std::string_view::npos) continue;
    section = line.substr(4, colon - 4);
    std::string_view value = line.substr(colon + 1);
    while (value.starts_with(' ')) value.remove_prefix(1);
    if (section == "kind") {
      is_find = value == "\"find-v1\"";
    } else if (section == "mode") {
      find.kind = quoted(value).value_or("");
    } else if (section == "variable") {
      find.variable = quoted(value).value_or("");
    } else if (section == "found") {
      find.found = quoted(value).value_or("");
    }
  }
  finish();
  return finds;
}

Place place_of(const fs::path& root, const std::string& where) {
  const fs::path path = real_path(where);
  const std::string text = path.generic_string();
  const auto relative = inside(root, path);
  if (text.find("/vcpkg_installed/") != std::string::npos ||
      text.find("/vcpkg/installed/") != std::string::npos) {
    return {true, "vcpkg"};
  }
  if (text.find("/.conan2/") != std::string::npos ||
      (relative && has_component(path, "generators"))) {
    return {true, "Conan"};
  }
  if (!relative) return {true, "this machine: " + prefix_of(path)};
  bool built = has_component(fs::path(*relative), names::project_dir);
  std::error_code error;
  for (fs::path folder = path; !built && folder != root && folder.has_relative_path();
       folder = folder.parent_path()) {
    if (fs::is_regular_file(folder / "conan_toolchain.cmake", error)) {
      return {true, "Conan: " + *relative};
    }
    built = fs::is_regular_file(folder / "CMakeCache.txt", error);
    if (folder == folder.parent_path()) break;
  }
  if (built) return {true, "a build folder: " + *relative};
  return {false, "the project: " + *relative};
}

namespace {

// The files project_cmake_files() listed, by the folder it was asked for.
std::map<fs::path, std::vector<fs::path>> listed_projects;

} // namespace

void project_files_changed() { listed_projects.clear(); }

const std::vector<fs::path>& project_cmake_files(const fs::path& project_root) {
  const auto [known, added] = listed_projects.try_emplace(project_root);
  std::vector<fs::path>& out = known->second;
  if (!added) return out;
  internal::count_tree_walk();
  std::error_code error;
  for (fs::recursive_directory_iterator it(project_root, error), end; !error && it != end;
       it.increment(error)) {
    const fs::path& path = it->path();
    std::error_code ignored;
    if (it->is_directory(ignored)) {
      const std::string folder = path.filename().string();
      if (folder == names::project_dir || folder == ".git" ||
          fs::exists(path / "CMakeCache.txt", ignored)) {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (path.filename() == "CMakeLists.txt" || path.extension() == ".cmake") {
      out.push_back(path);
    }
  }
  return out;
}

bool own_lookup(const Request& request) {
  const fs::path from(request.from);
  return request.depth == 0 && !has_component(from, "_deps") &&
         from.filename() != names::deps_file; // mud's own, for the dependencies
}

bool tool_from_platform(const Request& request) {
  if (!allowlisted(tool_allowlist(true), request.name)) return false;
  if (request.name == "PkgConfig") return true;
  // A component of Python's besides the interpreter is a library (Development.Embed): the build
  // judges it as any library, so it is left to the machine.
  if (request.name.starts_with("Python") &&
      std::ranges::any_of(request.components,
                          [](const std::string& component) { return component != "Interpreter"; })) {
    return false;
  }
  if (request.where.empty()) return true;
  const fs::path folder = fs::path(request.where).parent_path();
#ifdef _WIN32
  // There it searches the user's PATH too, without the folders of MSYS2 and Cygwin. The Python
  // interpreter is mud's own choice.
  return request.name.starts_with("Python") || !unix_layer_folder(folder);
#else
  const std::string text = folder.generic_string();
  return text == "/usr/bin" || text == "/bin" || text == "/usr/sbin" || text == "/sbin";
#endif
}

std::vector<Request> configured_requests(const fs::path& build_dir) {
  const fs::path hook_dir = build_dir / names::project_hook_dir;
  auto read = read_requests(hook_dir);
  if (!read) return {};
  std::vector<Request> requests = std::move(*read);
  const FoundPackages found = read_found_packages(hook_dir);
  if (!found.open) return requests;

  const auto cache = cache_entries(build_dir);
  const auto home = cache.find("CMAKE_HOME_DIRECTORY");
  const fs::path source = home == cache.end() ? fs::path() : project_source(home->second);
  const std::string output = read_file(configure_output_file(hook_dir)).value_or("");
  ModulesThatLookForNothing modules(source);
  for (std::size_t i = 0; i < requests.size(); ++i) {
    Request& request = requests[i];
    if (request.kind != Request::Kind::find_package || request.answer != Request::Answer::machine) {
      continue;
    }
    request.where = found_at(cache, request.name);
    request.found = std::ranges::find(found.names, request.name) != found.names.end();
    // A configure that stopped wrote no last list: of its last lookup only the cache and CMake's
    // own error tell. And a module that never sets <Name>_FOUND (FreeRDP's Findlibusb-1.0.cmake)
    // is on no list. A required lookup no error names was found: CMake went on after it, or the
    // project stopped for another reason.
    if (!request.found && (request.required || (!found.complete && !request.where.empty()))) {
      request.found =
          output.find("Could NOT find " + request.name) == std::string::npos &&
          output.find("provided by \"" + request.name + "\"") == std::string::npos &&
          output.find("configuration file for package \"" + request.name + "\"") ==
              std::string::npos;
    }
    if (!request.found) request.where.clear();
    if (request.found && request.where.empty() && !source.empty()) {
      request.where = modules.of(request.name);
    }
    // A file outside the source asked: a package's own, and so nested in the lookup that loaded
    // it, but for the wrapper vcpkg has its find_package run. A file of the project's own asks for
    // the project, also from a Find module that the store answers another lookup by.
    const fs::path from(request.from);
    if (!source.empty()) {
      request.depth = from.filename() == "vcpkg-cmake-wrapper.cmake" ||
                              under(source, real_path(from))
                          ? 0
                          : 1;
    }
    // The words of an isolated build's log: the platform's packages, and build tools that are
    // missing or where every build finds them.
    if (allowlisted(system_allowlist(this_os()), request.name)) {
      request.answer = Request::Answer::system;
    } else if (allowlisted(tool_allowlist(true), request.name) &&
               (!request.found || tool_from_platform(request))) {
      request.answer = Request::Answer::tool;
    }
  }
  return requests;
}

namespace {

// Whether a find command's result is one an isolated build finds too: the platform's.
bool platform_result(const LoggedFind& find, const HookState& platform,
                     const std::vector<fs::path>& roots) {
  const fs::path value = real_path(find.found);
  if (find.kind == "program") {
#ifdef _WIN32
    return !unix_layer_folder(value.parent_path());
#else
    const std::string folder = fs::path(find.found).parent_path().generic_string();
    return folder == "/usr/bin" || folder == "/bin" || folder == "/usr/sbin" || folder == "/sbin";
#endif
  }
  const fs::path given = fs::path(find.found).lexically_normal();
  if (std::ranges::none_of(roots, [&](const fs::path& root) {
        return under(root, value) || under(root, given);
      })) {
    return false;
  }
  if (platform.platform_roots.empty()) return true;
  // Linux: /usr holds every installed package beside the platform.
  std::vector<fs::path> files;
  if (find.kind == "path") {
    std::error_code error;
    for (const std::string& name : find.names) {
      if (fs::exists(given / name, error)) files.push_back(given / name);
    }
  } else {
    files.push_back(given);
  }
  return std::ranges::all_of(files, [&](const fs::path& file) {
    return platform_file(file, platform);
  });
}

} // namespace

Result<void> record_open_finds(const fs::path& build_dir, const fs::path& project_root,
                               const HookState& platform, const Compiler& compiler) {
  const std::string log =
      read_file(build_dir / "CMakeFiles" / "CMakeConfigureLog.yaml").value_or("");
  std::vector<fs::path> roots = platform_roots(compiler);
  for (fs::path& root : compiler_roots(compiler)) roots.push_back(std::move(root));
  const fs::path root = real_path(project_root);
  std::vector<std::pair<std::string, std::string>> machine;
  std::vector<MissingFind> missing;
  for (const LoggedFind& find : logged_finds(log, root)) {
    if (find.variable.starts_with("CMAKE_") || find.variable.starts_with("_CMAKE_") ||
        find.variable.starts_with(machine_library_prefix)) {
      continue;
    }
    if (find.found.empty()) {
      missing.push_back({find.kind, find.variable, find.names});
    } else if (place_of(root, find.found).machine && !platform_result(find, platform, roots)) {
      machine.emplace_back(find.variable, find.found);
    }
  }
  return write_finds(build_dir / names::project_hook_dir, machine, missing);
}

std::vector<fs::path> download_sources(const std::vector<fs::path>& cmake_files) {
  std::vector<fs::path> out;
  for (const fs::path& file : cmake_files) {
    if (read_file(file).value_or("").find("DOWNLOAD") != std::string::npos) out.push_back(file);
  }
  return out;
}

Result<void> record_downloads(const fs::path& hook_dir, std::string_view trace,
                              const fs::path& project_root,
                              const std::vector<fs::path>& traced) {
  std::string text;
  std::set<std::string> seen;
  for (const Download& download : traced_downloads(trace)) {
    // One with a hash is the project's to change, not the server's.
    if (!download.populate.empty() || !download.hash.empty() || !seen.insert(download.url).second) {
      continue;
    }
    text += download.url + '\t' + download_place(download, project_root) + '\n';
  }
  std::string files;
  for (const fs::path& file : traced) files += file.generic_string() + '\n';
  if (auto written = write_file(hook_dir / traced_file, files); !written) return written;
  return write_file(hook_dir / downloads_file, text);
}

bool traced_file_edited(const fs::path& hook_dir) {
  std::error_code error;
  const auto recorded_at = fs::last_write_time(hook_dir / downloads_file, error);
  if (error) return false;
  const std::string text = read_file(hook_dir / traced_file).value_or("");
  return std::ranges::any_of(lines_of(text), [&](std::string_view line) {
    const auto edited_at = fs::last_write_time(fs::path(line), error);
    return !error && edited_at > recorded_at;
  });
}

std::vector<std::pair<std::string, std::string>> recorded_downloads(const fs::path& hook_dir) {
  std::vector<std::pair<std::string, std::string>> out;
  const std::string text = read_file(hook_dir / downloads_file).value_or("");
  for (const std::string_view line : lines_of(text)) {
    const std::size_t tab = line.find('\t');
    if (tab == std::string_view::npos) continue;
    out.emplace_back(line.substr(0, tab), line.substr(tab + 1));
  }
  return out;
}

} // namespace mud
