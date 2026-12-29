// Leak checks, shared-library detection and pkg-config directory discovery.
// See docs/contracts/interception.md ("Leak checks", "Target discovery") and
// docs/contracts/toolchain.md ("Roots").
#include "inspect/inspect.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <iterator>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "nlohmann/json.hpp"
#include "util/cmake_reader.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"
#ifdef _WIN32
#include "util/win32.hpp"
#endif

namespace mud {
namespace {

namespace fs = std::filesystem;

// toolchain.md, "Search restrictions": subtracted from platform roots because
// toolchain::platform_roots returns Linux base folders without subtracting them.
constexpr std::array<std::string_view, 4> kIgnoredPrefixes = {
    "/usr/local",
    "/opt/homebrew",
    "/opt/local",
    "/home/linuxbrew/.linuxbrew",
};

// The C and C++ runtime and toolchain of Linux: what glibc installs (with libcrypt, which the
// compiler packages require), the dynamic loader, and the runtime libraries of GCC and Clang
// that the compiler links by itself or through Threads, OpenMP and the sanitizer flags.
constexpr std::string_view kRuntimeLibraries[] = {
    "c",       "c.musl-*",    "c_nonshared", "m",       "mvec",      "dl",      "pthread", "rt",
    "resolv",  "util",        "anl",     "crypt",     "BrokenLocale",     "thread_db",
    "ld-linux*", "gcc",       "gcc_s",   "gcc_eh",    "stdc++",  "stdc++fs", "stdc++exp",
    "supc++",  "atomic",      "quadmath", "gomp",     "itm",     "ssp",     "ssp_nonshared",
    "asan",    "ubsan",       "tsan",    "lsan",      "hwasan",  "c++",     "c++abi",
    "unwind",  "omp",         "clang_rt.*", "gfortran", "nsl",     "backtrace",
};

// The headers of glibc, of the kernel's interface (linux-libc-dev) and of libstdc++, by the
// first component of their path below /usr/include or its multiarch folder; and those musl has
// there that glibc leaves to the compiler (Alpine's /usr/include/stdbool.h).
constexpr std::string_view kRuntimeHeaders[] = {
    // Folders.
    "arpa", "asm", "asm-generic", "bits", "c++", "drm", "finclude", "gnu", "linux", "misc",
    "mtd", "net", "netash", "netatalk", "netax25", "neteconet", "netinet", "netipx", "netiucv",
    "netpacket", "netrom", "netrose", "nfs", "protocols", "rdma", "regulator", "rpc", "rpcsvc",
    "scsi", "sound", "sys", "video", "xen",
    // Files.
    "a.out.h", "aio.h", "aliases.h", "alloca.h", "ar.h", "argp.h", "argz.h", "assert.h",
    "byteswap.h", "complex.h", "cpio.h", "crypt.h", "ctype.h", "dirent.h", "dlfcn.h", "elf.h",
    "endian.h", "envz.h", "err.h", "errno.h", "error.h", "execinfo.h", "fcntl.h", "features.h",
    "features-time64.h", "fenv.h", "fmtmsg.h", "fnmatch.h", "fpu_control.h", "fstab.h", "fts.h",
    "ftw.h", "gconv.h", "getopt.h", "glob.h", "gnu-versions.h", "grp.h", "gshadow.h", "iconv.h",
    "ieee754.h", "ifaddrs.h", "inttypes.h", "langinfo.h", "lastlog.h", "libgen.h", "libintl.h",
    "limits.h", "link.h", "locale.h", "malloc.h", "math.h", "mcheck.h", "memory.h", "mntent.h",
    "monetary.h", "mqueue.h", "netdb.h", "nl_types.h", "nss.h", "obstack.h", "paths.h", "poll.h",
    "printf.h", "proc_service.h", "pthread.h", "pty.h", "pwd.h", "re_comp.h", "regex.h",
    "regexp.h", "resolv.h", "sched.h", "search.h", "semaphore.h", "setjmp.h", "sgtty.h",
    "shadow.h", "signal.h", "spawn.h", "stab.h", "stdbit.h", "stdc-predef.h", "stdint.h",
    "stdio.h", "stdio_ext.h", "stdlib.h", "string.h", "strings.h", "syscall.h", "sysexits.h",
    "syslog.h", "tar.h", "termio.h", "termios.h", "tgmath.h", "thread_db.h", "threads.h",
    "time.h", "ttyent.h", "uchar.h", "ucontext.h", "ulimit.h", "unistd.h", "utime.h", "utmp.h",
    "utmpx.h", "values.h", "wait.h", "wchar.h", "wctype.h", "wordexp.h", "xlocale.h",
    // Of glibc before 2.28 (Amazon Linux 2, Ubuntu 18.04).
    "_G_config.h", "libio.h", "ustat.h",
    // musl's.
    "float.h", "iso646.h", "stdalign.h", "stdarg.h", "stdbool.h", "stddef.h", "stdnoreturn.h",
    "stropts.h",
};

std::string ascii_lower(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

fs::path strip_trailing(fs::path path) {
  while (path.has_relative_path() && (path.filename().empty() || path.filename() == ".")) {
    path = path.parent_path();
  }
  return path;
}

fs::path normalize_path(const fs::path& path) {
  if (path.empty()) {
    return {};
  }
  return strip_trailing(path.lexically_normal());
}

fs::path resolve_path(const fs::path& path) {
  if (path.empty()) {
    return {};
  }
  std::error_code error;
  fs::path resolved = fs::canonical(path, error);
  if (error) {
    error.clear();
    resolved = fs::weakly_canonical(path, error);
    if (error) {
      resolved = path.lexically_normal();
    }
  }
  return strip_trailing(std::move(resolved));
}

// Component-wise prefix check on already-normalized paths.
bool is_within(const fs::path& path, const fs::path& root) {
  if (path.empty() || root.empty()) {
    return false;
  }
  auto pit = path.begin();
  auto rit = root.begin();
  for (; rit != root.end(); ++rit, ++pit) {
    if (pit == path.end() || *pit != *rit) {
      return false;
    }
  }
  return true;
}

void add_root_variants(std::vector<fs::path>& out, const fs::path& raw) {
  if (raw.empty()) {
    return;
  }
  const fs::path normalized = normalize_path(raw);
  if (!normalized.empty() && std::find(out.begin(), out.end(), normalized) == out.end()) {
    out.push_back(normalized);
  }
  const fs::path resolved = resolve_path(raw);
  if (!resolved.empty() && std::find(out.begin(), out.end(), resolved) == out.end()) {
    out.push_back(resolved);
  }
}

enum class RootKind { outside, allowed, platform, tool, sdk };

// Matches paths against allowed and platform roots, applying symlink resolution and
// subtracting the ignored prefixes from platform roots.
class RootMatcher {
public:
  explicit RootMatcher(const Roots& roots) {
    for (const fs::path& root : roots.allowed) {
      add_root_variants(allowed_, root);
    }
    for (const fs::path& root : roots.platform) {
      add_root_variants(platform_, root);
    }
    for (const std::string_view ignored : kIgnoredPrefixes) {
      add_root_variants(ignored_, fs::path(ignored));
    }
    // A tool's or an SDK's folder that holds the root folder, a platform root or an ignored
    // prefix would take in the machine.
    for (const auto& [folders, list] :
         {std::pair{&roots.tools, &tools_}, std::pair{&roots.sdks, &sdks_}}) {
      for (const fs::path& raw : *folders) {
        std::vector<fs::path> variants;
        add_root_variants(variants, raw);
        const bool broad = std::ranges::any_of(variants, [&](const fs::path& dir) {
          const auto holds = [&](const fs::path& root) { return is_within(root, dir); };
          return !dir.has_relative_path() || std::ranges::any_of(platform_, holds) ||
                 std::ranges::any_of(ignored_, holds);
        });
        if (!broad) {
          list->insert(list->end(), variants.begin(), variants.end());
        }
      }
    }
  }

  RootKind classify(const fs::path& path) const {
    const std::string key = path.string();
    if (const auto it = cache_.find(key); it != cache_.end()) {
      return it->second;
    }

    const fs::path normalized = normalize_path(path);
    const fs::path resolved = resolve_path(path);

    // Where the path leads, links followed: a link inside an allowed folder that points
    // outside it is outside.
    const auto matches_any = [&](const std::vector<fs::path>& list) {
      return std::ranges::any_of(list,
                                 [&](const fs::path& root) { return is_within(resolved, root); });
    };

    bool matched_ignored = false;
    bool allowed_under_ignored = true;
    for (const fs::path* candidate : {&normalized, &resolved}) {
      for (const fs::path& ignored : ignored_) {
        if (!is_within(*candidate, ignored)) {
          continue;
        }
        matched_ignored = true;
        bool covered_by_specific_allowed = false;
        for (const std::vector<fs::path>* list : {&allowed_, &tools_, &sdks_}) {
          for (const fs::path& allowed : *list) {
            if (is_within(*candidate, allowed) && is_within(allowed, ignored) &&
                allowed != ignored) {
              covered_by_specific_allowed = true;
              break;
            }
          }
        }
        if (!covered_by_specific_allowed) {
          allowed_under_ignored = false;
          break;
        }
      }
      if (!allowed_under_ignored) {
        break;
      }
    }

    RootKind result = RootKind::outside;
    if (matched_ignored && !allowed_under_ignored) {
      result = RootKind::outside;
    } else if (matches_any(allowed_)) {
      result = RootKind::allowed;
    } else if (matches_any(tools_)) {
      result = RootKind::tool;
    } else if (matches_any(sdks_)) {
      result = RootKind::sdk;
    } else if (matches_any(platform_)) {
      result = RootKind::platform;
    }
    cache_.emplace(key, result);
    return result;
  }

  // Whether `path`, with links resolved, lies under a platform root and not under an allowed
  // root or an ignored prefix.
  bool resolves_into_platform(const fs::path& path) const {
    const fs::path resolved = resolve_path(path);
    const auto under = [&](const std::vector<fs::path>& list) {
      return std::ranges::any_of(list, [&](const fs::path& root) { return is_within(resolved, root); });
    };
    return under(platform_) && !under(allowed_) && !under(ignored_);
  }

  const std::vector<fs::path>& platform() const { return platform_; }

private:
  std::vector<fs::path> allowed_;
  std::vector<fs::path> platform_;
  std::vector<fs::path> ignored_;
  std::vector<fs::path> tools_;
  std::vector<fs::path> sdks_;
  mutable std::unordered_map<std::string, RootKind> cache_;
};

bool is_all_digits(std::string_view text) {
  if (text.empty()) {
    return false;
  }
  for (const char ch : text) {
    if (ch < '0' || ch > '9') {
      return false;
    }
  }
  return true;
}

bool is_framework_dirname(std::string_view dirname) {
  const std::string lower = ascii_lower(dirname);
  return lower.size() > 10 && lower.ends_with(".framework");
}

bool has_framework_component(const fs::path& path) {
  for (const fs::path& part : path.parent_path()) {
    if (is_framework_dirname(part.string())) {
      return true;
    }
  }
  return false;
}

// Library paths: files inside a `*.framework/` bundle, filenames containing `.so.` (including
// non-numeric version suffixes), or filenames ending in .a, .so, .dylib, .tbd, .lib, .dll
// (ignoring trailing numeric version suffixes).
bool is_library_path(const fs::path& path) {
  if (has_framework_component(path)) {
    return true;
  }
  std::string name = ascii_lower(path.filename().string());
  if (name.find(".so.") != std::string::npos) {
    return true;
  }
  while (true) {
    const std::size_t dot = name.rfind('.');
    if (dot == std::string::npos || !is_all_digits(std::string_view(name).substr(dot + 1))) {
      break;
    }
    name.resize(dot);
  }
  constexpr std::array<std::string_view, 6> kSuffixes = {
      ".a", ".so", ".dylib", ".tbd", ".lib", ".dll",
  };
  for (const std::string_view suffix : kSuffixes) {
    if (name.ends_with(suffix)) {
      return true;
    }
  }
  return false;
}

// Whether `name` is one of `patterns`, where a pattern that ends in '*' stands for every name
// that begins with what comes before it.
template <typename Patterns> bool matches_name(std::string_view name, const Patterns& patterns) {
  for (const auto& raw : patterns) {
    const std::string_view pattern(raw);
    if (pattern.ends_with('*') ? name.starts_with(pattern.substr(0, pattern.size() - 1))
                               : name == pattern) {
      return true;
    }
  }
  return false;
}

// The name `-l` takes for a library file name: "libbrotlidec.so.1" gives "brotlidec",
// "ld-linux-x86-64.so.2" gives "ld-linux-x86-64", "libclang_rt.asan-x86_64.a" gives
// "clang_rt.asan-x86_64".
std::string library_name(std::string_view filename) {
  std::string name(filename);
  if (const std::size_t so = name.find(".so"); so != std::string::npos &&
                                                (so + 3 == name.size() || name[so + 3] == '.')) {
    name.resize(so);
  } else {
    while (true) {
      const std::size_t dot = name.rfind('.');
      if (dot == std::string::npos || !is_all_digits(std::string_view(name).substr(dot + 1))) {
        break;
      }
      name.resize(dot);
    }
    for (const std::string_view suffix : {".a", ".so", ".dylib", ".tbd", ".lib", ".dll"}) {
      if (name.ends_with(suffix)) {
        name.resize(name.size() - suffix.size());
        break;
      }
    }
  }
  if (name.starts_with("lib") && name.size() > 3) {
    name.erase(0, 3);
  }
  return name;
}

bool is_header_name(std::string_view filename) {
  const std::string lower = ascii_lower(filename);
  for (const std::string_view suffix :
       {".h", ".hh", ".hpp", ".hxx", ".h++", ".inl", ".ipp", ".tcc"}) {
    if (lower.ends_with(suffix)) {
      return true;
    }
  }
  return false;
}

// What is the platform's under the platform roots, by Roots::platform_contents.
class PlatformJudge {
public:
  PlatformJudge(const Roots& roots, const RootMatcher& matcher)
      : contents_(roots.platform_contents), matcher_(matcher) {
    if (contents_) {
      for (const fs::path& dir : contents_->include_dirs) {
        add_root_variants(include_dirs_, dir);
      }
    }
  }

  bool restricted() const { return contents_.has_value(); }

  bool library_name_allowed(std::string_view name) const {
    return !contents_ || matches_name(name, contents_->libraries);
  }

  // A library file under a platform root: the platform's by its own name and by the name of
  // what it resolves to.
  bool library_allowed(const fs::path& path) const {
    if (!contents_) {
      return true;
    }
    return library_name_allowed(library_name(path.filename().string())) &&
           library_name_allowed(library_name(resolve_path(path).filename().string()));
  }

  // A library file that is the machine's and not the platform's, under a platform root or a link
  // that leads there.
  bool machine_library(const fs::path& path) const {
    return contents_ && matcher_.resolves_into_platform(path) && !library_allowed(path);
  }

  // A header, or an include folder, under a platform root.
  bool header_allowed(const fs::path& path) const {
    if (!contents_) {
      return true;
    }
    const fs::path normalized = normalize_path(path);
    for (const fs::path& dir : include_dirs_) {
      if (is_within(normalized, dir)) {
        return true;
      }
    }
    for (const fs::path& root : matcher_.platform()) {
      if (!is_within(normalized, root)) {
        continue;
      }
      std::vector<std::string> parts;
      for (const fs::path& part : normalized.lexically_relative(root)) {
        parts.push_back(part.string());
      }
      if (!parts.empty() && parts[0] == "include") {
        std::size_t first = 1;
        // A multiarch folder: x86_64-linux-gnu, arm-linux-gnueabihf.
        if (parts.size() > 2 && parts[1].find("-linux-") != std::string::npos) {
          first = 2;
        }
        return first >= parts.size() || matches_name(parts[first], contents_->headers);
      }
      // The kernel's interface as Debian 13 installs it, which include/<triple>/asm links to.
      if (parts.size() > 3 && parts[0] == "lib" && parts[1] == "linux" && parts[2] == "uapi") {
        return true;
      }
      // The compiler's own folders: lib/gcc/<triple>/<version>/include,
      // lib/llvm-<version>/lib/clang/<version>/include, and libc++'s in lib/llvm-<version>/include
      // (c++/v1, <triple>/c++/v1), where the headers of LLVM's own libraries are too.
      const auto part = [&](std::size_t i) {
        return i < parts.size() ? std::string_view(parts[i]) : std::string_view();
      };
      for (std::size_t i = 0; i < parts.size() && i < 3; ++i) {
        if (parts[i] == "gcc" || parts[i] == "clang") {
          return true;
        }
        if (parts[i].starts_with("llvm-")) {
          return part(i + 1) == "lib" ? part(i + 2) == "clang"
                                      : part(i + 2) == "c++" || part(i + 3) == "c++";
        }
      }
      return false;
    }
    return true;
  }

  // A path found under a platform root, or resolving into one: whether it is the platform's.
  // Files other than libraries, and files and folders outside an include folder, are.
  bool allowed(const fs::path& path) const {
    if (!contents_) {
      return true;
    }
    if (is_library_path(path)) {
      return library_allowed(path);
    }
    std::error_code error;
    if (fs::is_directory(path, error)) {
      return !under_include(path) || header_allowed(path);
    }
    // Some have no extension (Eigen/Dense).
    if (is_header_name(path.filename().string()) || under_include(path)) {
      return header_allowed(path);
    }
    return true;
  }

  // A dependency ninja recorded under a platform root: a header, or a linker input when CMake
  // records link dependencies. The toolchain's startup objects (Scrt1.o, crti.o, crtbeginS.o)
  // are the platform's; libraries take the library rule; everything else the header rule. A
  // CMake file is there because the configure read it (AUTOMOC's step depends on every one):
  // the hook has judged the lookup that led to it, and nothing of it is compiled in.
  bool dependency_allowed(const fs::path& path) const {
    if (!contents_) {
      return true;
    }
    if (is_library_path(path)) {
      return library_allowed(path);
    }
    if (const std::string extension = ascii_lower(path.extension().string());
        extension == ".o" || extension == ".cmake") {
      return true;
    }
    return header_allowed(path);
  }

private:
  // Whether `path` is in an include folder of a platform root: include, or a package's own
  // (lib/<triple>/glib-2.0/include).
  bool under_include(const fs::path& path) const {
    const fs::path normalized = normalize_path(path);
    return std::ranges::any_of(matcher_.platform(), [&](const fs::path& root) {
      return is_within(normalized, root) &&
             std::ranges::any_of(normalized.lexically_relative(root),
                                 [](const fs::path& part) { return part == "include"; });
    });
  }

  const std::optional<PlatformContents>& contents_;
  const RootMatcher& matcher_;
  std::vector<fs::path> include_dirs_;
};

bool is_executable_regular_file(const fs::path& path) {
  std::error_code error;
  const fs::file_status st = fs::status(path, error);
  if (error || !fs::is_regular_file(st)) {
    return false;
  }
#ifndef _WIN32
  return access(path.c_str(), X_OK) == 0;
#else
  // Windows has no executable bit: a program is known by its extension.
  const std::string ext = ascii_lower(path.extension().string());
  return ext == ".exe" || ext == ".com" || ext == ".bat" || ext == ".cmd";
#endif
}

bool is_tool_executable(const fs::path& path) {
  if (!is_executable_regular_file(path)) {
    return false;
  }
  if (is_library_path(path)) {
    return false;
  }
  const fs::path resolved = resolve_path(path);
  if (resolved != path && is_library_path(resolved)) {
    return false;
  }
  return true;
}

std::string_view strip_cr(std::string_view line) {
  if (!line.empty() && line.back() == '\r') {
    line.remove_suffix(1);
  }
  return line;
}

bool is_path_start_delimiter(char ch) {
  return ch == ' ' || ch == '\t' || ch == '"' || ch == '\'' || ch == ';' || ch == '(' ||
         ch == '[' || ch == ',' || ch == '=' || ch == ':';
}

bool is_path_end_delimiter(char ch) {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '"' || ch == '\'' ||
         ch == ';' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' ||
         ch == '}' || ch == '<' || ch == '>' || ch == ',' || ch == '=' || ch == ':';
}

// The length of the root of an absolute path that begins at text[pos]: 1 for `/` (not `//`),
// and on Windows 3 for a drive, `C:/` or `C:\`; 0 when none begins there.
std::size_t absolute_root_length(std::string_view text, std::size_t pos) {
  if (pos >= text.size()) {
    return 0;
  }
  if (text[pos] == '/') {
    return pos + 1 < text.size() && text[pos + 1] == '/' ? 0 : 1;
  }
#ifdef _WIN32
  const char drive = text[pos];
  if (((drive >= 'a' && drive <= 'z') || (drive >= 'A' && drive <= 'Z')) &&
      pos + 2 < text.size() && text[pos + 1] == ':' &&
      (text[pos + 2] == '/' || text[pos + 2] == '\\')) {
    return 3;
  }
#endif
  return 0;
}

// Checks whether an absolute path that begins at text[pos] stands alone: at the start, after a
// delimiter, or joined to a compiler or linker flag.
bool is_absolute_path_start(std::string_view text, std::size_t pos) {
  if (absolute_root_length(text, pos) == 0) {
    return false;
  }
  if (pos == 0 || is_path_start_delimiter(text[pos - 1])) {
    return true;
  }
  // Compiler and linker flags with no space before the path: -I/path, -L/path, -F/path,
  // -isystem/path, -iquote/path, -idirafter/path, -iframework/path.
  const auto joined_to = [&](std::string_view flag) {
    return pos >= flag.size() && text.substr(pos - flag.size(), flag.size()) == flag &&
           (pos == flag.size() || is_path_start_delimiter(text[pos - flag.size() - 1]));
  };
  for (const std::string_view flag : {"-I", "-L", "-F", "-isystem", "-iquote", "-idirafter",
                                      "-iframework"}) {
    if (joined_to(flag)) {
      return true;
    }
  }
#ifdef _WIN32
  return joined_to("/I"); // MSVC's /IC:/path
#else
  return false;
#endif
}

bool exists_non_root_absolute(const fs::path& path) {
  if (!path.is_absolute() || !path.has_relative_path()) {
    return false;
  }
  std::error_code error;
  return fs::exists(path, error) && !error;
}

// Extracts candidate absolute paths from a plain span (tokens separated by delimiters).
void scan_tokens_for_paths(std::string_view text, std::vector<fs::path>& out) {
  std::size_t i = 0;
  while (i < text.size()) {
    // Skip runs of multiple slashes ("//...") so URLs and comments are not split mid-run.
    if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
      while (i < text.size() && text[i] == '/') {
        ++i;
      }
      continue;
    }
    if (!is_absolute_path_start(text, i)) {
      ++i;
      continue;
    }
    // Past the root: a drive's ':' is part of the path, not a delimiter.
    const std::size_t root = absolute_root_length(text, i);
    std::size_t end = i + root;
    while (end < text.size() && !is_path_end_delimiter(text[end])) {
      ++end;
    }
    // A blank may be part of the path, which nothing here quotes: `prefix=/Users/ann lee/.mud` is
    // not /Users/ann. It is when the folder or file with the blank in its name exists.
    while (end < text.size() && text[end] == ' ' && end - i > root) {
      const auto next_end = [&](std::size_t from, bool part) {
        while (from < text.size() && !is_path_end_delimiter(text[from]) &&
               !(part && text[from] == '/')) {
          ++from;
        }
        return from;
      };
      const std::size_t name = next_end(end + 1, true);
      if (name == end + 1 ||
          !exists_non_root_absolute(fs::path(text.substr(i, name - i)))) {
        break;
      }
      end = next_end(name, false);
    }
    if (end - i > root) {
      out.emplace_back(text.substr(i, end - i));
    }
    i = end;
  }
}

// Extracts candidate absolute paths from a quoted string (which may hold a path containing spaces,
// a CMake `;`-separated list, or compiler/linker flags).
void scan_string_value_for_paths(std::string_view value, std::vector<fs::path>& out) {
  std::size_t begin = 0;
  while (begin <= value.size()) {
    const std::size_t semi = value.find(';', begin);
    const std::size_t end = semi == std::string_view::npos ? value.size() : semi;
    const std::string_view part = value.substr(begin, end - begin);
    if (part.size() > 1 && absolute_root_length(part, 0) > 0) {
      const fs::path whole(part);
      if (exists_non_root_absolute(whole)) {
        out.push_back(whole);
      } else {
        scan_tokens_for_paths(part, out);
      }
    } else if (!part.empty()) {
      scan_tokens_for_paths(part, out);
    }
    if (semi == std::string_view::npos) {
      break;
    }
    begin = semi + 1;
  }
}

// Unescapes a CMake/shell double-quoted string segment, preserving paths intact.
void scan_text_file_for_paths(std::string_view content, bool strip_hash_comments,
                              bool allow_single_quote, std::vector<fs::path>& out) {
  while (!content.empty()) {
    const std::size_t nl = content.find('\n');
    const std::string_view line =
        strip_cr(nl == std::string_view::npos ? content : content.substr(0, nl));
    content.remove_prefix(nl == std::string_view::npos ? content.size() : nl + 1);

    std::size_t i = 0;
    std::size_t plain_begin = 0;
    while (i < line.size()) {
      if (strip_hash_comments && line[i] == '#') {
        scan_tokens_for_paths(line.substr(plain_begin, i - plain_begin), out);
        plain_begin = line.size();
        i = line.size();
        break;
      }
      if (line[i] == '"' || (allow_single_quote && line[i] == '\'')) {
        scan_tokens_for_paths(line.substr(plain_begin, i - plain_begin), out);
        const char quote = line[i];
        ++i;
        std::string unescaped;
        while (i < line.size() && line[i] != quote) {
          if (quote == '"' && line[i] == '\\' && i + 1 < line.size()) {
            const char next = line[i + 1];
            if (next == '"' || next == '\\' || next == '$' || next == ';') {
              unescaped.push_back(next);
              i += 2;
              continue;
            }
          }
          unescaped.push_back(line[i]);
          ++i;
        }
        if (i < line.size() && line[i] == quote) {
          ++i;
        }
        scan_string_value_for_paths(unescaped, out);
        plain_begin = i;
        continue;
      }
      ++i;
    }
    if (plain_begin < line.size()) {
      scan_tokens_for_paths(line.substr(plain_begin), out);
    }
  }
}

bool is_cmake_word(char ch) {
  return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
         ch == '_';
}

// The commands whose arguments name places to look in. Not every command that begins with
// `find_` does: find_package_message() and find_package_handle_standard_args() are given what was
// found.
bool is_search_command(std::string_view name) {
  constexpr std::array<std::string_view, 6> commands = {
      "find_library", "find_path",    "find_file",
      "find_program", "find_package", "find_dependency",
  };
  return std::ranges::find(commands, name) != commands.end();
}

// Whether a package's users read the variable `name`, by the names CMake packages give what they
// found (FOO_LIBRARIES, FOO_INCLUDE_DIRS), whatever its own file does with it.
bool is_result_variable(std::string_view name) {
  const std::string lower = ascii_lower(name);
  constexpr std::array<std::string_view, 8> endings = {
      "_library",     "_libraries",    "_libs",         "_library_dir",
      "_library_dirs", "_include_dir", "_include_dirs", "_includes",
  };
  return std::ranges::any_of(endings,
                             [&](std::string_view ending) { return lower.ends_with(ending); });
}

// `content`, an installed CMake file, with the places it searches blanked (lines kept) and added
// to `places`: the arguments of the search commands (PATHS /Library/Frameworks, HINTS /opt/local),
// and of every set() of a variable that is used only there (SFMLConfig.cmake's FIND_SFML_PATHS)
// and is not one the package's users read. A search place is not something found; what was found
// reaches the package's users through other commands, which stay.
std::string blank_search_places(std::string_view content, std::string& places) {
  std::string out(content);
  std::vector<CMakeCommand> calls;
  CMakeReader reader(content);
  while (auto call = reader.next()) {
    if (call->close != std::string_view::npos) {
      calls.push_back(std::move(*call));
    }
  }
  const auto arguments = [&](const CMakeCommand& call) {
    return content.substr(call.open + 1, call.close - call.open - 1);
  };
  // The variable a set() defines, and where its value starts.
  const auto defined = [&](const CMakeCommand& call) -> std::pair<std::string, std::size_t> {
    const std::string_view args = arguments(call);
    std::size_t begin = 0;
    while (begin < args.size() && std::isspace(static_cast<unsigned char>(args[begin])) != 0) {
      ++begin;
    }
    std::size_t end = begin;
    while (end < args.size() && is_cmake_word(args[end])) {
      ++end;
    }
    if (call.name != "set" || end == begin) {
      return {"", 0};
    }
    return {std::string(args.substr(begin, end - begin)), end};
  };

  std::set<std::string> searched; // ${...} inside a search command's arguments
  std::set<std::string> used;     // every other word
  for (const CMakeCommand& call : calls) {
    const std::string_view args = arguments(call);
    if (is_search_command(call.name)) {
      for (std::size_t at = args.find("${"); at != std::string_view::npos;
           at = args.find("${", at + 2)) {
        const std::size_t close = args.find('}', at);
        if (close != std::string_view::npos) {
          searched.emplace(args.substr(at + 2, close - at - 2));
        }
      }
      continue;
    }
    const std::string_view rest = args.substr(defined(call).second);
    for (std::size_t at = 0; at < rest.size();) {
      std::size_t end = at;
      while (end < rest.size() && is_cmake_word(rest[end])) {
        ++end;
      }
      if (end > at) {
        used.emplace(rest.substr(at, end - at));
        at = end;
      } else {
        ++at;
      }
    }
  }

  for (const CMakeCommand& call : calls) {
    std::size_t from = call.open + 1;
    if (!is_search_command(call.name)) {
      const auto [name, value] = defined(call);
      if (name.empty() || !searched.contains(name) || used.contains(name) ||
          is_result_variable(name)) {
        continue;
      }
      from += value;
    }
    places.append(content.substr(from, call.close - from));
    places += '\n';
    for (std::size_t i = from; i < call.close; ++i) {
      if (out[i] != '\n') {
        out[i] = ' ';
      }
    }
  }
  return out;
}

void scan_json_for_paths(const nlohmann::json& node, std::vector<fs::path>& out) {
  if (node.is_string()) {
    scan_string_value_for_paths(node.get_ref<const std::string&>(), out);
  } else if (node.is_array()) {
    for (const nlohmann::json& item : node) {
      scan_json_for_paths(item, out);
    }
  } else if (node.is_object()) {
    for (const auto& [key, val] : node.items()) {
      (void)key;
      scan_json_for_paths(val, out);
    }
  }
}

bool is_shared_library_filename(std::string_view filename) {
  const std::string lower = ascii_lower(filename);
  if (lower.size() > 6 && lower.ends_with(".dylib")) {
    return true;
  }
  if (lower.size() > 3 && lower.ends_with(".so")) {
    return true;
  }
  if (lower.size() > 4 && lower.ends_with(".dll")) {
    return true;
  }
  const std::size_t so_dot = lower.find(".so.");
  if (so_dot != std::string::npos && so_dot > 0 && so_dot + 4 < lower.size()) {
    return true;
  }
  return false;
}

Result<fs::path> require_existing_dir(const fs::path& prefix) {
  std::error_code error;
  if (!fs::exists(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "folder does not exist"));
  }
  if (!fs::is_directory(prefix, error) || error) {
    return fail("cannot inspect " + prefix.string() + ": " +
                (error ? os_message(error) : "it is not a folder"));
  }
  return normalize_path(prefix);
}

// What a link-interface item gives the linker, generator expressions taken off: `$<LINK_ONLY:x>`,
// `$<INSTALL_INTERFACE:x>` and a condition `$<$<...>:x>` give x. Nothing for
// `$<BUILD_INTERFACE:...>` or what cannot be read.
std::optional<std::string> link_item_value(std::string_view item) {
  while (item.starts_with("$<")) {
    if (!item.ends_with('>') || item.starts_with("$<BUILD_INTERFACE:")) {
      return std::nullopt;
    }
    // The ':' that ends the expression's head, outside nested expressions.
    int depth = 0;
    std::size_t colon = std::string_view::npos;
    for (std::size_t i = 2; i + 1 < item.size(); ++i) {
      if (item[i] == '$' && item[i + 1] == '<') {
        ++depth;
        ++i;
      } else if (item[i] == '>') {
        --depth;
      } else if (item[i] == ':' && depth == 0) {
        colon = i;
        break;
      }
    }
    if (colon == std::string_view::npos) {
      return std::nullopt;
    }
    item = item.substr(colon + 1, item.size() - colon - 2);
  }
  if (item.find("$<") != std::string_view::npos) {
    return std::nullopt;
  }
  return std::string(item);
}

// Whether the linker, told `-l<name>`, takes a library mud built or the platform's: a file of
// that name in one of `dirs` or in the lib folders of `prefixes`, or a platform library. `dirs`
// may name the machine's folders (`-L/usr/lib/x86_64-linux-gnu`): what they hold does not count.
bool linkable(std::string_view name, const std::vector<fs::path>& dirs,
              const std::vector<fs::path>& prefixes, const PlatformJudge& judge) {
  if (name.starts_with(':')) {
    name.remove_prefix(1); // -l:libfoo.a names the file
    return linkable(library_name(name), dirs, prefixes, judge);
  }
  if (judge.library_name_allowed(name)) {
    return true;
  }
  std::vector<fs::path> folders = dirs;
  for (const fs::path& prefix : prefixes) {
    folders.push_back(prefix / "lib");
    folders.push_back(prefix / "lib64");
  }
  for (const fs::path& folder : folders) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      const std::string filename = it->path().filename().string();
      if (is_library_path(it->path()) && filename.starts_with("lib") &&
          library_name(filename) == name && !judge.machine_library(it->path())) {
        return true;
      }
    }
  }
  return false;
}

// The words of a linker flag, or of several in one string: `-lz -lpng`, `-Wl,-Bstatic,-lpng`,
// `SHELL:-Wl,--whole-archive /x/libfoo.a`, `LINKER:-lpng`.
std::vector<std::string> flag_words(std::string_view flag) {
  for (const std::string_view prefix : {"SHELL:", "LINKER:"}) {
    if (flag.starts_with(prefix)) {
      flag.remove_prefix(prefix.size());
    }
  }
  std::vector<std::string> words;
  while (!flag.empty()) {
    const std::size_t end = std::min(flag.find_first_of(" \t,"), flag.size());
    if (end > 0) {
      words.emplace_back(flag.substr(0, end));
    }
    flag.remove_prefix(std::min(end + 1, flag.size()));
  }
  return words;
}

// The library `-l<name>` asks for, wherever in `prefixes` it is, relative to its prefix. A link
// to one of the machine's is not it.
std::optional<std::string> library_anywhere(std::string_view name,
                                            const std::vector<fs::path>& prefixes,
                                            const PlatformJudge& judge) {
  for (const fs::path& prefix : prefixes) {
    std::error_code error;
    for (fs::recursive_directory_iterator it(prefix, error), end; !error && it != end;
         it.increment(error)) {
      const std::string filename = it->path().filename().string();
      if (filename.starts_with("lib") && is_library_path(it->path()) &&
          library_name(filename) == name && !judge.machine_library(it->path())) {
        return generic_relative(it->path(), prefix);
      }
    }
  }
  return std::nullopt;
}

// The `-l` check of check_installed_files: each `-l` of a `.pc` file names a library mud built
// or the platform's.
void check_pc_libraries(const PkgConfigFile& parsed, const std::string& where,
                        const std::vector<fs::path>& prefixes, const PlatformJudge& judge,
                        std::vector<Leak>& leaks, std::vector<MisplacedLibrary>& misplaced) {
  std::vector<fs::path> dirs;
  for (const std::vector<std::string>* list : {&parsed.libs, &parsed.libs_private}) {
    for (const std::string& arg : *list) {
      if (arg.starts_with("-L") && arg.size() > 2) {
        dirs.emplace_back(arg.substr(2));
      }
    }
  }
  std::vector<std::string> flags;
  for (const std::vector<std::string>* list : {&parsed.libs, &parsed.libs_private}) {
    for (std::size_t i = 0; i < list->size(); ++i) {
      const std::string& arg = (*list)[i];
      // A flag that holds a CMake list names no library: pkg-config passes it on as one word,
      // which no linker takes, so nothing of the machine reaches a user through it. Its paths
      // are checked with the file's other paths.
      if (arg.find(';') != std::string::npos) {
        continue;
      }
      if (arg == "-l" && i + 1 < list->size()) {
        flags.push_back(arg + (*list)[++i]);
      } else if (arg.starts_with("-Wl,")) {
        std::ranges::move(flag_words(arg), std::back_inserter(flags));
      } else {
        flags.push_back(arg);
      }
    }
  }
  std::set<std::string> seen;
  for (const std::string& arg : flags) {
    if (arg.starts_with("-l") && arg.size() > 2 && seen.insert(arg).second &&
        !linkable(std::string_view(arg).substr(2), dirs, prefixes, judge)) {
      // One the build made and the file looks for in the wrong folder is no library of the
      // machine's, whether or not the machine has one of that name.
      if (auto library = library_anywhere(std::string_view(arg).substr(2), prefixes, judge)) {
        misplaced.push_back(MisplacedLibrary{where, arg, std::move(*library)});
      } else {
        leaks.push_back(Leak{where, fs::path(arg)});
      }
    }
  }
}

// The modules a `.pc` file requires that neither `prefixes` (the entry and what it was built
// against) nor the platform's `.pc` files provide. Not a leak: nothing of the machine went into
// the build, and the pkg-config mud gives consumers reads the store only. The machine is not
// looked at, so the answer is the same on every machine.
void unresolved_pc_requires(const PkgConfigFile& parsed, const std::string& where,
                            const std::vector<fs::path>& prefixes, const Roots& roots,
                            std::vector<UnresolvedRequire>& unresolved) {
  const std::vector<std::string> none;
  const std::vector<std::string>& system_pc =
      roots.platform_contents ? roots.platform_contents->pc_names : none;
  std::set<std::string> seen;
  for (const std::vector<PkgConfigModule>* list :
       {&parsed.requires_public, &parsed.requires_private}) {
    for (const auto& [module, op, version] : *list) {
      if (!seen.insert(module).second ||
          std::ranges::find(system_pc, module) != system_pc.end()) {
        continue;
      }
      bool provided = false;
      for (const fs::path& prefix : prefixes) {
        std::error_code error;
        for (fs::recursive_directory_iterator it(prefix, error), end; !error && it != end;
             it.increment(error)) {
          if (it->path().filename() == module + ".pc") {
            provided = true;
            break;
          }
        }
        if (provided) {
          break;
        }
      }
      if (!provided) {
        unresolved.push_back(UnresolvedRequire{where, module});
      }
    }
  }
}

// The files of a package's sources that an installed `.cmake`, `.pc` or `.cps` file can be a copy
// of, by name; read the first time one is asked for. Sources never change once unpacked
// (store.md), so a copy holds only what the package's authors wrote, the same on every machine.
class SourceCopies {
public:
  explicit SourceCopies(fs::path sources) : sources_(std::move(sources)) {}

  // Whether `content`, the text of the installed `file`, is that of a source file of its name.
  bool copied(const fs::path& file, std::string_view content) {
    if (sources_.empty()) {
      return false;
    }
    if (!indexed_) {
      indexed_ = true;
      std::error_code error;
      fs::recursive_directory_iterator it(sources_, fs::directory_options::skip_permission_denied,
                                          error);
      for (const fs::recursive_directory_iterator end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        if (it->is_directory(ignored) && it->path().filename() == ".git") {
          it.disable_recursion_pending();
        } else if (it->is_regular_file(ignored) && !ignored) {
          by_name_.emplace(it->path().filename().string(), it->path());
        }
      }
    }
    const auto [first, last] = by_name_.equal_range(file.filename().string());
    for (auto at = first; at != last; ++at) {
      std::error_code error;
      if (fs::file_size(at->second, error) == content.size() && !error) {
        auto source = read_file(at->second);
        if (source && *source == content) {
          return true;
        }
      }
    }
    return false;
  }

private:
  fs::path sources_;
  bool indexed_ = false;
  std::unordered_multimap<std::string, fs::path> by_name_;
};

} // namespace

std::vector<fs::path> interpreter_dirs(const fs::path& python) {
  std::vector<fs::path> dirs;
  if (python.empty()) {
    return dirs;
  }
  Command command;
  command.program = python;
  command.args = {"-I", "-c",
                  "import sys, sysconfig\n"
                  "print(sys.base_prefix)\n"
                  "print(sysconfig.get_path('include'))\n"
                  "print(sysconfig.get_path('platinclude'))\n"};
  auto ran = capture(command);
  if (!ran || ran->exit_code != 0) {
    return dirs;
  }
  std::string_view out = ran->out;
  while (!out.empty()) {
    const std::size_t nl = out.find('\n');
    const std::string_view line = strip_cr(out.substr(0, nl));
    out.remove_prefix(nl == std::string_view::npos ? out.size() : nl + 1);
    const fs::path dir(line);
    std::error_code error;
    if (dir.is_absolute() && fs::is_directory(dir, error)) {
      const fs::path resolved = resolve_path(dir);
      if (std::ranges::find(dirs, resolved) == dirs.end()) {
        dirs.push_back(resolved);
      }
    }
  }
  return dirs;
}

bool allowed_path(const fs::path& path, const Roots& roots) {
  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  switch (matcher.classify(path)) {
  case RootKind::allowed:
    return !(judge.restricted() && is_library_path(path) &&
             matcher.resolves_into_platform(path) && !judge.allowed(path));
  case RootKind::platform: return judge.allowed(path);
  case RootKind::sdk: return true;
  case RootKind::outside:
  case RootKind::tool: break;
  }
  return false;
}

PlatformContents linux_platform_contents(const fs::path& system_pc_dir) {
  PlatformContents contents;
  contents.libraries.assign(std::begin(kRuntimeLibraries), std::end(kRuntimeLibraries));
  contents.headers.assign(std::begin(kRuntimeHeaders), std::end(kRuntimeHeaders));
  for (const std::string& header : system_header_names()) {
    contents.headers.push_back(header);
  }
  std::vector<fs::path> files;
  std::error_code error;
  for (fs::directory_iterator it(system_pc_dir, error), end; !error && it != end;
       it.increment(error)) {
    if (it->path().extension() == ".pc") {
      files.push_back(it->path());
    }
  }
  std::ranges::sort(files);
  const std::array<fs::path, 2> broad = {"/usr/include", "/usr/local/include"};
  for (const fs::path& file : files) {
    contents.pc_names.push_back(file.stem().string());
    auto text = read_file(file);
    if (!text) {
      continue;
    }
    auto parsed = parse_pkgconfig(*text, {{"pcfiledir", file.parent_path().generic_string()}});
    if (!parsed) {
      continue;
    }
    for (const std::vector<std::string>* list : {&parsed->libs, &parsed->libs_private}) {
      for (const std::string& arg : *list) {
        if (arg.starts_with("-l") && arg.size() > 2 &&
            std::ranges::find(contents.libraries, arg.substr(2)) == contents.libraries.end()) {
          contents.libraries.push_back(arg.substr(2));
        }
      }
    }
    for (std::size_t i = 0; i < parsed->cflags.size(); ++i) {
      const std::string& arg = parsed->cflags[i];
      std::string value;
      for (const std::string_view flag :
           {"-isystem", "-iquote", "-idirafter", "-iframework", "-I"}) {
        if (arg == flag && i + 1 < parsed->cflags.size()) {
          value = parsed->cflags[++i];
        } else if (arg.starts_with(flag) && arg.size() > flag.size()) {
          value = arg.substr(flag.size());
        }
        if (!value.empty()) {
          break;
        }
      }
      if (value.empty()) {
        continue;
      }
      const fs::path dir = normalize_path(fs::path(value));
      const bool multiarch = dir.parent_path() == "/usr/include" &&
                             dir.filename().string().find("-linux-") != std::string::npos;
      if (dir.is_absolute() && !multiarch && std::ranges::find(broad, dir) == broad.end() &&
          std::ranges::find(contents.include_dirs, dir) == contents.include_dirs.end()) {
        contents.include_dirs.push_back(dir);
      }
    }
  }
  return contents;
}

CacheFindings check_cache(std::string_view cache_text, const Roots& roots) {
  CacheFindings findings;
  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  std::set<std::pair<std::string, std::string>> seen_leaks;
  std::set<std::pair<std::string, std::string>> seen_tools;
  std::set<std::pair<std::string, std::string>> seen_system;

  while (!cache_text.empty()) {
    const std::size_t nl = cache_text.find('\n');
    const std::string_view line =
        strip_cr(nl == std::string_view::npos ? cache_text : cache_text.substr(0, nl));
    cache_text.remove_prefix(nl == std::string_view::npos ? cache_text.size() : nl + 1);

    if (line.empty() || line[0] == '#' || line[0] == '/' || line[0] == ' ' || line[0] == '\t') {
      continue;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }
    const std::string_view lhs = line.substr(0, eq);
    const std::size_t colon = lhs.rfind(':');
    if (colon == std::string_view::npos || colon == 0) {
      continue;
    }
    const std::string_view key = lhs.substr(0, colon);
    const std::string_view type = lhs.substr(colon + 1);
    if (type != "FILEPATH" && type != "PATH") {
      continue;
    }
    // Where the build writes, not what it took from the machine: a nested build that sets no
    // install prefix holds CMake's default, /usr/local or C:/Program Files/<project>. Writing
    // outside the prefix is the install check's to find.
    if (key == "CMAKE_INSTALL_PREFIX" || key == "CMAKE_STAGING_PREFIX" ||
        (key.starts_with("CMAKE_INSTALL_") && key.ends_with("DIR"))) {
      continue;
    }

    const std::string_view value = line.substr(eq + 1);
    std::size_t begin = 0;
    while (begin <= value.size()) {
      const std::size_t semi = value.find(';', begin);
      const std::size_t end = semi == std::string_view::npos ? value.size() : semi;
      const std::string_view item = value.substr(begin, end - begin);
      if (!item.empty()) {
        const fs::path path(item);
        std::error_code error;
        // A device (/dev/urandom, which curl 7 caches as RANDOM_FILE) is the kernel's: nothing
        // installed on the machine, the same on every one.
        const bool device = fs::is_character_file(path, error) || fs::is_block_file(path, error);
        if (path.is_absolute() && !device && fs::exists(path, error) && !error) {
          RootKind kind = matcher.classify(path);
          // A library of mud's that is a link to one of the machine's is the machine's.
          if (kind == RootKind::allowed && judge.restricted() && is_library_path(path) &&
              matcher.resolves_into_platform(path)) {
            kind = RootKind::platform;
          }
          if (kind == RootKind::platform && !judge.allowed(path)) {
            kind = RootKind::outside;
          }
          if (kind == RootKind::allowed) {
            // Allowed root: nothing reported.
          } else if (kind == RootKind::tool || is_tool_executable(path)) {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_tools.emplace(entry, path_str).second) {
              findings.tools_used.push_back(PathNote{entry, path_str});
            }
          } else if (kind == RootKind::platform || kind == RootKind::sdk) {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_system.emplace(entry, path_str).second) {
              findings.system_paths.push_back(PathNote{entry, path_str});
            }
          } else {
            const std::string entry(key);
            const std::string path_str(item);
            if (seen_leaks.emplace(entry, path_str).second) {
              findings.leaks.push_back(Leak{entry, path});
            }
          }
        }
      }
      if (semi == std::string_view::npos) {
        break;
      }
      begin = semi + 1;
    }
  }

  return findings;
}

std::vector<fs::path> build_inputs(std::string_view build_ninja, const fs::path& build_dir) {
  const fs::path base = build_dir.lexically_normal();
  std::set<std::string> written;
  while (!build_ninja.empty()) {
    // One statement, which `$` before a line's end continues.
    std::size_t end = build_ninja.find('\n');
    while (end != std::string_view::npos &&
           strip_cr(build_ninja.substr(0, end)).ends_with('$')) {
      end = build_ninja.find('\n', end + 1);
    }
    const std::string_view statement = build_ninja.substr(0, end);
    build_ninja.remove_prefix(end == std::string_view::npos ? build_ninja.size() : end + 1);
    if (!statement.starts_with("build ")) {
      continue;
    }
    // Its words after the colon: the rule, then the inputs, some after `|` or `||`.
    bool inputs = false;
    bool rule = true;
    bool variable = false; // a path CMake writes with one is of the build folder
    std::string word;
    const auto end_word = [&] {
      if (inputs && !word.empty() && !word.starts_with('|')) {
        if (!rule && !variable) {
          written.insert(word);
        }
        rule = false;
      }
      word.clear();
      variable = false;
    };
    for (std::size_t i = 6; i < statement.size(); ++i) {
      const char c = statement[i];
      if (c == '$' && i + 1 < statement.size()) {
        const char escaped = statement[++i];
        if (escaped == ' ' || escaped == ':' || escaped == '$') {
          word += escaped;
        } else if (escaped != '\n' && escaped != '\r') {
          variable = true;
        }
      } else if (c == ' ' || c == '\r') {
        end_word();
      } else if (c == ':' && !inputs) {
        word.clear();
        variable = false;
        inputs = true;
      } else {
        word += c;
      }
    }
    end_word();
  }
  std::vector<fs::path> files;
  std::set<fs::path> seen;
  for (const std::string& word : written) {
    fs::path file = (base / word).lexically_normal(); // `word` itself when it is absolute
    const fs::path below = file.lexically_relative(base);
    if ((below.empty() || *below.begin() == "..") && seen.insert(file).second) {
      files.push_back(std::move(file));
    }
  }
  return files;
}

namespace {

bool is_object_name(std::string_view output) {
  const std::string name = ascii_lower(output);
  return name.ends_with(".o") || name.ends_with(".obj");
}

// Takes the first line off `text`.
std::string_view take_line(std::string_view& text) {
  const std::size_t end = std::min(text.find('\n'), text.size());
  const std::string_view line = strip_cr(text.substr(0, end));
  text.remove_prefix(std::min(end + 1, text.size()));
  return line;
}

// The path of an indented line of `ninja -t deps`, or empty for any other line.
std::string_view listed_file(std::string_view line) {
  const std::size_t start = line.find_first_not_of(" \t");
  return start == 0 || start == std::string_view::npos ? std::string_view() : line.substr(start);
}

// GNU's linker writes a path with spaces into its dependency file as it is, and Ninja reads the
// words as files. The file whose first word is `word`, when joined with the lines at the start of
// `rest` it is one that exists; those lines are then taken off.
std::optional<fs::path> joined_file(std::string_view word, std::string_view& rest) {
  std::string joined(word);
  std::string_view ahead = rest;
  std::error_code error;
  while (true) {
    const std::string_view next = listed_file(take_line(ahead));
    if (next.empty() || fs::path(next).is_absolute()) {
      return std::nullopt;
    }
    joined.append(" ").append(next);
    if (fs::is_regular_file(joined, error)) {
      rest = ahead;
      return fs::path(joined);
    }
  }
}

} // namespace

HeaderFindings check_headers(std::string_view ninja_deps_text,
                             const std::filesystem::path& build_dir, const Roots& roots) {
  HeaderFindings findings;
  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  std::unordered_set<std::string> seen_headers;
  std::string current_object;
#ifdef _WIN32
  // The compiler wrote these paths, in UTF-8 only when it had a console that is (Utf8Console).
  const std::string read_text = win32::text_of_tool(ninja_deps_text);
  ninja_deps_text = read_text;
#endif

  while (!ninja_deps_text.empty()) {
    const std::string_view line = take_line(ninja_deps_text);

    if (line.empty()) {
      current_object.clear();
      continue;
    }

    if (line[0] == ' ' || line[0] == '\t') {
      const std::string_view dep = listed_file(line);
      if (dep.empty()) {
        continue;
      }
      const fs::path raw_path(dep);
      fs::path full_path;
      fs::path reported_path;
      if (raw_path.is_absolute()) {
        full_path = raw_path;
        reported_path = raw_path;
      } else {
        if (build_dir.empty()) {
          continue;
        }
        full_path = build_dir / raw_path;
        reported_path = normalize_path(full_path);
      }
      RootKind kind = matcher.classify(full_path);
      if (kind == RootKind::outside && raw_path.is_absolute() && !is_object_name(current_object)) {
        if (auto joined = joined_file(dep, ninja_deps_text)) {
          full_path = std::move(*joined);
          reported_path = full_path;
          kind = matcher.classify(full_path);
        }
      }
      if (kind == RootKind::outside ||
          (kind == RootKind::platform && !judge.dependency_allowed(full_path))) {
        const std::string norm_key = normalize_path(full_path).generic_string();
        if (seen_headers.insert(norm_key).second) {
          // A header may lie in a framework, whose every file is_library_path takes for one.
          if (is_library_path(full_path.filename()) && !is_object_name(current_object)) {
            findings.programs_link.push_back(
                PathNote{current_object, reported_path.generic_string()});
          } else {
            findings.leaks.push_back(Leak{current_object, std::move(reported_path)});
          }
        }
      }
      continue;
    }

    // Non-indented line: "<object>: #deps <N>, deps mtime <T> (VALID)" or "<object>: deps not found".
    std::size_t colon = line.find(": #deps ");
    if (colon == std::string_view::npos) {
      colon = line.find(": deps not found");
    }
    if (colon == std::string_view::npos) {
      colon = line.find(": ");
    }
    if (colon == std::string_view::npos) {
      colon = line.rfind(':');
    }
    if (colon != std::string_view::npos) {
      current_object = std::string(line.substr(0, colon));
    } else {
      current_object = std::string(line);
    }
  }

  return findings;
}

Result<InstalledFindings> check_installed_files(const std::filesystem::path& prefix,
                                                const Roots& roots,
                                                const std::vector<fs::path>& built_against,
                                                const std::filesystem::path& sources) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::vector<fs::path> files;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    const std::string ext = ascii_lower(it->path().extension().string());
    if (ext == ".cmake" || ext == ".pc" || ext == ".cps") {
      files.push_back(it->path());
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  std::sort(files.begin(), files.end(), [&](const fs::path& a, const fs::path& b) {
    return generic_relative(a, *root) < generic_relative(b, *root);
  });

  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  InstalledFindings findings;
  std::vector<fs::path> prefixes = {*root};
  prefixes.insert(prefixes.end(), built_against.begin(), built_against.end());
  SourceCopies copies(sources);

  for (const fs::path& file : files) {
    auto content = read_file(file);
    if (!content) {
      return std::unexpected(content.error());
    }

    std::vector<fs::path> candidates;
    const std::string ext = ascii_lower(file.extension().string());
    if (ext == ".cps") {
      const nlohmann::json parsed = nlohmann::json::parse(*content, nullptr, false);
      if (!parsed.is_discarded()) {
        scan_json_for_paths(parsed, candidates);
      } else {
        scan_text_file_for_paths(*content, false, false, candidates);
      }
    } else if (ext == ".cmake") {
      std::string places;
      scan_text_file_for_paths(blank_search_places(*content, places), true, false, candidates);
      // A place to search is a folder. A library named where one belongs is found on the machine
      // that has it; a program is a tool.
      std::vector<fs::path> searched;
      scan_text_file_for_paths(places, true, false, searched);
      std::error_code ignored;
      for (const fs::path& path : searched) {
        if (!fs::is_directory(path, ignored) && !is_tool_executable(path)) {
          candidates.push_back(path);
        }
      }
    } else {
      scan_text_file_for_paths(*content, true, ext == ".pc", candidates);
    }
    std::optional<PkgConfigFile> pc;
    if (ext == ".pc") {
      if (auto parsed =
              parse_pkgconfig(*content, {{"pcfiledir", file.parent_path().generic_string()}})) {
        pc = std::move(*parsed);
        // What the flags come to: `${libdir}/libpng.so` is no path until libdir is known.
        for (const std::vector<std::string>* list : {&pc->cflags, &pc->libs, &pc->libs_private}) {
          for (const std::string& arg : *list) {
            // The path of -I or -L whole: it may hold a space.
            const bool joined = arg.starts_with("-I") || arg.starts_with("-L");
            scan_string_value_for_paths(std::string_view(arg).substr(joined ? 2 : 0), candidates);
          }
        }
      }
    }

    const std::string where = generic_relative(file, *root);
    std::vector<Leak> found;
    std::unordered_set<std::string> seen_in_file;
    for (const fs::path& candidate : candidates) {
      if (!exists_non_root_absolute(candidate)) {
        continue;
      }
      const RootKind kind = matcher.classify(candidate);
      const bool machine_library = kind == RootKind::allowed && judge.restricted() &&
                                   is_library_path(candidate) &&
                                   matcher.resolves_into_platform(candidate);
      if (kind == RootKind::outside || kind == RootKind::tool ||
          ((kind == RootKind::platform || machine_library) && !judge.allowed(candidate))) {
        const std::string norm_key = normalize_path(candidate).generic_string();
        if (seen_in_file.insert(norm_key).second) {
          found.push_back(Leak{where, candidate});
        }
      }
    }
    if (pc) {
      if (judge.restricted()) {
        check_pc_libraries(*pc, where, prefixes, judge, found, findings.misplaced);
      }
      for (const std::vector<std::string>* list : {&pc->cflags, &pc->libs, &pc->libs_private}) {
        for (const std::string& arg : *list) {
          if (arg.find(';') != std::string::npos) {
            findings.list_flags.push_back(ListFlag{where, arg});
          }
        }
      }
      unresolved_pc_requires(*pc, where, prefixes, roots, findings.unresolved);
    }
    // A copy of a source file names what its authors wrote, not what the build found here.
    if (!found.empty() && !copies.copied(file, *content)) {
      findings.leaks.insert(findings.leaks.end(), found.begin(), found.end());
    }
  }

  return findings;
}

namespace {

// Whether a library called `name` exists in the platform's library folders. A name that is not
// there cannot have been picked up from the machine: a target's link line often carries
// libraries of other platforms (`-ladvapi32` behind a Windows-only condition).
bool platform_has_library(std::string_view given, const Roots& roots) {
  std::string name(given);
  if (name.starts_with(':')) {
    name = library_name(name.substr(1)); // -l:libfoo.a names the file
  }
  const auto holds = [&](const fs::path& folder) {
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      const std::string filename = it->path().filename().string();
      if (filename.starts_with("lib") && is_library_path(it->path()) &&
          library_name(filename) == name) {
        return true;
      }
    }
    return false;
  };
  for (const fs::path& root : roots.platform) {
    for (const char* sub : {"lib", "lib64", "lib32"}) {
      const fs::path folder = root.filename() == sub ? root : root / sub;
      if (holds(folder)) {
        return true;
      }
      std::error_code error;
      for (fs::directory_iterator it(folder, error), end; !error && it != end;
           it.increment(error)) {
        if (it->is_directory(error) && holds(it->path())) {
          return true; // a multi-architecture folder such as lib/x86_64-linux-gnu
        }
      }
    }
  }
  return false;
}

} // namespace

std::vector<Leak> check_links(const std::vector<LinkItem>& links, const Roots& roots,
                              const std::vector<fs::path>& library_prefixes) {
  std::vector<Leak> leaks;
  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  std::set<std::pair<std::string, std::string>> seen;
  // A library named by a flag or a bare name, which the linker looks for on the machine.
  const auto name_refused = [&](std::string_view name) {
    return !linkable(name, {}, library_prefixes, judge) && platform_has_library(name, roots);
  };
  const auto path_refused = [&](const fs::path& path) {
    const RootKind kind = matcher.classify(path);
    if (!judge.restricted() || kind == RootKind::outside || kind == RootKind::tool) {
      return exists_non_root_absolute(path) && !allowed_path(path, roots);
    }
    return is_library_path(path) &&
           (kind == RootKind::platform ||
            (kind == RootKind::allowed && matcher.resolves_into_platform(path))) &&
           !judge.library_allowed(path);
  };
  const auto refuse = [&](const std::string& target, const std::string& item) {
    if (seen.emplace(target, item).second) {
      leaks.push_back(Leak{target, fs::path(item)});
    }
  };
  for (const LinkItem& link : links) {
    const std::optional<std::string> item = link_item_value(link.item);
    if (!item || item->empty()) {
      continue;
    }
    const fs::path path(*item);
    if (item->starts_with('-') || item->starts_with("LINKER:") || item->starts_with("SHELL:")) {
      // One item may hold several flags, which CMake passes on as they are.
      for (const std::string& word : flag_words(*item)) {
        const fs::path file(word);
        if (word.starts_with("-l") && word.size() > 2
                ? judge.restricted() && name_refused(std::string_view(word).substr(2))
                : file.is_absolute() && is_library_path(file) && path_refused(file)) {
          refuse(link.target, word);
        }
      }
    } else if (path.is_absolute()) {
      if (path_refused(path)) {
        refuse(link.target, *item);
      }
    } else if (judge.restricted() && item->find("::") == std::string::npos &&
               item->find('/') == std::string::npos) {
      // `A::B` is a target the probe could not resolve, reported elsewhere.
      if (name_refused(is_library_path(path) ? library_name(*item) : *item)) {
        refuse(link.target, *item);
      }
    }
  }
  return leaks;
}

std::vector<Leak> check_variables(const std::vector<LinkItem>& variables, const Roots& roots,
                                  const std::vector<fs::path>& library_prefixes) {
  std::vector<LinkItem> libraries;
  std::vector<Leak> leaks;
  for (const LinkItem& item : variables) {
    const std::string lower = ascii_lower(item.target);
    if (lower.ends_with("_library") || lower.ends_with("_libraries") || lower.ends_with("_libs")) {
      libraries.push_back(item);
      continue;
    }
    const fs::path folder(link_item_value(item.item).value_or(""));
    if (exists_non_root_absolute(folder) && !allowed_path(folder, roots)) {
      leaks.push_back(Leak{item.target, folder});
    }
  }
  std::vector<Leak> linked = check_links(libraries, roots, library_prefixes);
  leaks.insert(leaks.end(), std::make_move_iterator(linked.begin()),
               std::make_move_iterator(linked.end()));
  return leaks;
}

Result<std::vector<std::string>> find_shared_libraries(const std::filesystem::path& prefix) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::vector<std::string> found;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code st_error;
    const fs::file_status st = it->symlink_status(st_error);
    if (st_error || fs::is_symlink(st)) {
      continue;
    }
    const std::string filename = it->path().filename().string();
    if (fs::is_directory(st)) {
      if (is_framework_dirname(filename)) {
        found.push_back(generic_relative(it->path(), *root));
        it.disable_recursion_pending();
      }
      continue;
    }
    if (fs::is_regular_file(st) && is_shared_library_filename(filename)) {
      found.push_back(generic_relative(it->path(), *root));
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  std::sort(found.begin(), found.end());
  return found;
}

bool installs_import_library(const fs::path& prefix) {
  std::error_code error;
  for (fs::recursive_directory_iterator it(prefix, error), end; !error && it != end;
       it.increment(error)) {
    if (ascii_lower(it->path().extension().string()) == ".lib") {
      return true;
    }
  }
  return false;
}

std::vector<std::string> needed_libraries(std::string_view elf) {
  if (elf.size() < 0x40 || !elf.starts_with("\x7f" "ELF")) {
    return {};
  }
  const bool wide = elf[4] == 2;
  const bool big = elf[5] == 2;
  bool whole = true; // no read went past the end
  const auto number = [&](std::uint64_t at, std::size_t size) {
    std::uint64_t value = 0;
    if (at > elf.size() || elf.size() - at < size) {
      whole = false;
      return value;
    }
    for (std::size_t i = 0; i < size; ++i) {
      const std::size_t byte = big ? i : size - 1 - i;
      value = value << 8 | static_cast<unsigned char>(elf[static_cast<std::size_t>(at) + byte]);
    }
    return value;
  };
  const std::size_t word = wide ? 8 : 4;
  const std::uint64_t segments = number(wide ? 0x20 : 0x1c, word);
  const std::uint64_t segment_size = number(wide ? 0x36 : 0x2a, 2);
  const std::uint64_t segment_count = number(wide ? 0x38 : 0x2c, 2);
  struct Segment {
    std::uint64_t type, offset, address, size;
  };
  std::vector<Segment> all;
  for (std::uint64_t i = 0; whole && i < segment_count; ++i) {
    const std::uint64_t at = segments + i * segment_size;
    all.push_back({number(at, 4), number(at + (wide ? 8 : 4), word),
                   number(at + (wide ? 16 : 8), word), number(at + (wide ? 32 : 16), word)});
  }
  constexpr std::uint64_t load = 1, dynamic = 2, needed = 1, strings = 5;
  std::vector<std::uint64_t> names;
  std::uint64_t table = 0; // where the names are, as an address
  for (const Segment& segment : all) {
    if (segment.type != dynamic) {
      continue;
    }
    for (std::uint64_t at = 0; whole && at + 2 * word <= segment.size; at += 2 * word) {
      const std::uint64_t tag = number(segment.offset + at, word);
      const std::uint64_t value = number(segment.offset + at + word, word);
      if (tag == 0) {
        break;
      }
      if (tag == needed) {
        names.push_back(value);
      } else if (tag == strings) {
        table = value;
      }
    }
  }
  const auto home = std::ranges::find_if(all, [&](const Segment& segment) {
    return segment.type == load && table >= segment.address &&
           table - segment.address < segment.size;
  });
  std::vector<std::string> out;
  if (!whole || home == all.end()) {
    return out;
  }
  for (const std::uint64_t name : names) {
    const std::uint64_t at = home->offset + (table - home->address) + name;
    if (at >= elf.size()) {
      continue;
    }
    const std::string_view rest = elf.substr(static_cast<std::size_t>(at));
    out.emplace_back(rest.substr(0, rest.find('\0')));
  }
  return out;
}

Result<std::vector<Leak>> check_shared_libraries(const fs::path& prefix,
                                                 const std::vector<std::string>& files,
                                                 const Roots& roots,
                                                 const std::vector<fs::path>& library_prefixes) {
  std::vector<Leak> leaks;
  const RootMatcher matcher(roots);
  const PlatformJudge judge(roots, matcher);
  if (!judge.restricted()) {
    return leaks;
  }
  std::vector<fs::path> beside;
  for (const std::string& file : files) {
    beside.push_back((prefix / file).parent_path());
  }
  for (const std::string& file : files) {
    std::error_code error;
    if (!fs::is_regular_file(prefix / file, error)) {
      continue;
    }
    const auto bytes = read_file(prefix / file);
    if (!bytes) {
      return std::unexpected(bytes.error());
    }
    for (const std::string& name : needed_libraries(*bytes)) {
      if (!linkable(library_name(name), beside, library_prefixes, judge)) {
        leaks.push_back(Leak{file, name});
      }
    }
  }
  return leaks;
}

Result<std::vector<std::string>> find_pkgconfig_dirs(const std::filesystem::path& prefix) {
  auto root = require_existing_dir(prefix);
  if (!root) {
    return std::unexpected(root.error());
  }

  std::set<std::string> dirs;
  std::error_code error;
  fs::recursive_directory_iterator it(*root, error);
  const fs::recursive_directory_iterator end;
  for (; !error && it != end; it.increment(error)) {
    std::error_code ignored;
    if (!it->is_regular_file(ignored) || ignored) {
      continue;
    }
    if (ascii_lower(it->path().extension().string()) == ".pc") {
      dirs.insert(generic_relative(it->path().parent_path(), *root));
    }
  }
  if (error) {
    return fail("cannot inspect " + root->string() + ": " + os_message(error));
  }

  return std::vector<std::string>(dirs.begin(), dirs.end());
}

} // namespace mud
