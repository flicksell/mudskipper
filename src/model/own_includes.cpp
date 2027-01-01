#include "model/own_includes.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <set>
#include <string_view>
#include <utility>

#include "model/source_kind.hpp"

namespace mud {
namespace {

// Headers that Linux and macOS both have, and the C++ library's that a plain file may be called as.
bool is_of_every_system(std::string_view name) {
  static const std::set<std::string_view> names = {
      "assert.h", "complex.h", "ctype.h", "errno.h", "fenv.h", "float.h", "inttypes.h", "iso646.h",
      "limits.h", "locale.h", "math.h", "setjmp.h", "signal.h", "stdalign.h", "stdarg.h", "stdatomic.h",
      "stdbool.h", "stddef.h", "stdint.h", "stdio.h", "stdlib.h", "string.h", "tgmath.h", "time.h",
      "wchar.h", "wctype.h", "memory.h", "alloca.h", "dirent.h", "dlfcn.h", "err.h", "fcntl.h",
      "fnmatch.h", "getopt.h", "glob.h", "grp.h", "iconv.h", "langinfo.h", "libgen.h", "netdb.h",
      "poll.h", "pthread.h", "pwd.h", "regex.h", "sched.h", "search.h", "semaphore.h", "spawn.h",
      "strings.h", "syslog.h", "termios.h", "unistd.h", "utime.h", "wordexp.h"};
  return names.contains(name);
}
bool is_of_cpp(std::string_view name) {
  static const std::set<std::string_view> names = {"version", "new",    "memory", "string", "span",
                                                   "ranges",  "random", "list",   "map",    "set"};
  return names.contains(name);
}
// And those that one of the systems has.
bool is_of_some_system(std::string_view name) {
  static const std::set<std::string_view> names = {
      "byteswap.h", "conio.h", "direct.h", "elf.h", "endian.h", "error.h", "features.h", "intrin.h",
      "io.h", "link.h", "malloc.h", "process.h", "pty.h", "stdnoreturn.h", "sysexits.h", "tchar.h",
      "term.h", "threads.h", "uchar.h", "ucontext.h", "windows.h", "winsock2.h"};
  return names.contains(name) || is_of_every_system(name) || is_of_cpp(name);
}

// As the file systems of macOS and Windows compare names.
std::string lowered(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

std::string joined(const std::string& folder, std::string_view name) {
  return std::filesystem::path(folder + "/" + std::string(name)).lexically_normal().generic_string();
}

struct Word {
  std::size_t line;
  bool angled;
  std::string_view name;
};

// The <x.h> and "x.h" on the lines of `text` for the preprocessor: of #include and #import, of
// __has_include, and of a macro that an #include goes by.
std::vector<Word> header_words(std::string_view text) {
  std::vector<Word> out;
  std::size_t number = 0;
  while (!text.empty()) {
    const std::size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    ++number;
    const std::size_t start = line.find_first_not_of(" \t");
    if (start == std::string_view::npos || line[start] != '#') continue;
    for (std::size_t at = line.find_first_of("<\"", start); at != std::string_view::npos;
         at = line.find_first_of("<\"", at + 1)) {
      const char close = line[at] == '<' ? '>' : '"';
      const std::size_t stop = line.find(close, at + 1);
      if (stop == std::string_view::npos) continue;
      const std::string_view name = line.substr(at + 1, stop - at - 1);
      if (name.empty() || name.find_first_of(" \t<") != std::string_view::npos) continue;
      out.push_back({number, close == '>', name});
      at = stop;
    }
  }
  return out;
}

std::string folder_of(const std::string& file) {
  const std::size_t slash = file.rfind('/');
  return slash == std::string::npos ? "." : file.substr(0, slash);
}

// The project's files by their paths in lower case.
using Paths = std::map<std::string, std::string>;

const std::string* file_in(const Paths& paths, const std::vector<std::string>& folders,
                           std::string_view name) {
  for (const std::string& folder : folders) {
    const auto found = paths.find(lowered(joined(folder, name)));
    if (found != paths.end()) return &found->second;
  }
  return nullptr;
}

// The header that `<name>` is for `target` only when it looks in the folders for `#include "x.h"` too.
const std::string* own_header(const Paths& paths, const Package& package, const Target& target,
                              std::string_view name) {
  const bool is_library = target.kind == TargetKind::library;
  if (file_in(paths, target.private_includes, name) != nullptr ||
      (is_library && file_in(paths, target.public_includes, name) != nullptr)) {
    return nullptr;
  }
  const std::string* own = file_in(paths, target.quote_includes, name);
  if (own == nullptr || is_library || !package.library) return own;
  // A folder that the library gives its users, src/ itself perhaps, comes after the target's own.
  return file_in(paths, package.library->public_includes, name) == own ? nullptr : own;
}

} // namespace

void find_own_includes(Package& package, const std::vector<std::string>& files,
                       const std::function<std::string(const std::string&)>& read) {
  package.angled.clear();
  package.hiding.clear();
  std::vector<const Target*> targets;
  if (package.library) targets.push_back(&*package.library);
  for (const Target& target : package.executables) targets.push_back(&target);
  for (const Target& target : package.tests) targets.push_back(&target);
  std::erase_if(targets, [](const Target* target) { return target->quote_includes.empty(); });
  if (targets.empty()) return;

  Paths paths;
  for (const std::string& file : files) paths.emplace(lowered(file), file);
  for (const Template& one : package.templates) paths.emplace(lowered(one.output()), one.output());

  // The files that are compiled, each with the targets it is of, and the headers in their folders,
  // which any of the targets may include.
  std::map<std::string, std::vector<const Target*>> looked_at;
  std::set<std::string> folders = {"src", "tests"};
  for (const Target* target : targets) {
    for (const std::string& source : target->sources) {
      looked_at[source].push_back(target);
      folders.insert(folder_of(source));
    }
    for (const auto* more : {&target->public_includes, &target->private_includes}) {
      folders.insert(more->begin(), more->end());
    }
  }
  for (const std::string& file : files) {
    if (!is_header(file)) continue;
    std::string folder = folder_of(file);
    while (!folders.contains(folder) && folder != ".") folder = folder_of(folder);
    // Of the project's own folder only what is beside a source: it holds everything.
    if (folders.contains(folder) && (folder != "." || folder_of(file) == ".")) looked_at[file] = targets;
  }

  std::set<std::string> quoted; // the headers that some file has in quotes
  std::vector<OwnInclude> angled;
  for (const auto& [file, of] : looked_at) {
    const std::string text = read(file);
    for (const Word& word : header_words(text)) {
      if (!word.angled) {
        if (const auto* header = file_in(paths, {folder_of(file), "src", "tests"}, word.name)) {
          quoted.insert(*header);
        }
        continue;
      }
      if (is_of_cpp(word.name)) continue;
      for (const Target* target : of) {
        if (const auto* header = own_header(paths, package, *target, word.name)) {
          angled.push_back({file, word.line, std::string(word.name), *header});
          break;
        }
      }
    }
  }
  // A project that writes "getopt.h" for its own means the system's with <getopt.h>.
  std::erase_if(angled, [&](const OwnInclude& one) {
    return is_of_every_system(one.name) && quoted.contains(one.header);
  });
  package.angled = std::move(angled);
  if (package.angled.empty()) return;

  for (std::string& file : named_as_the_systems(files)) {
    if (std::ranges::find(package.angled, file, &OwnInclude::header) == package.angled.end()) {
      package.hiding.push_back(std::move(file));
    }
  }
}

std::vector<std::string> named_as_the_systems(const std::vector<std::string>& files) {
  std::vector<std::string> out;
  for (const std::string_view folder : {"src/", "tests/"}) {
    for (const std::string& file : files) {
      if (file.starts_with(folder) && is_of_some_system(std::string_view(file).substr(folder.size()))) {
        out.push_back(file);
      }
    }
  }
  return out;
}

std::string own_includes_warning(const std::vector<std::pair<std::string, const Package*>>& packages) {
  const auto in = [](const std::string& dir, const std::string& file) {
    return dir == "." ? file : dir + "/" + file;
  };
  const OwnInclude* first = nullptr;
  std::string first_dir;
  std::size_t count = 0;
  std::string hiding;
  for (const auto& [dir, package] : packages) {
    count += package->angled.size();
    if (first == nullptr && !package->angled.empty()) {
      first = &package->angled.front();
      first_dir = dir;
    }
    for (const std::string& file : package->hiding) {
      hiding += (hiding.empty() ? "`" : ", `") + in(dir, file) + "`";
    }
  }
  if (first == nullptr) return {};
  const bool of_system = is_of_some_system(first->name);
  std::string out = in(first_dir, first->file) + ":" + std::to_string(first->line) + " includes `<" +
                    first->name + ">`, which is this project's own `" + in(first_dir, first->header) +
                    "`" + (of_system ? " and not the system's" : "") + ": write `\"" + first->name +
                    "\"`" + (of_system ? ", or give the file another name if you mean the system's" : "");
  if (count > 1) {
    out += "; the same in " + std::to_string(count - 1) + (count == 2 ? " more place" : " more places");
  }
  if (!hiding.empty()) {
    out += ". Until then `<...>` looks in the project first, and " + hiding +
           " may be taken for the system's header of that name";
  }
  return out;
}

} // namespace mud
