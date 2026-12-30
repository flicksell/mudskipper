// `mud doctor`: checks what building needs on this machine, one line each with what to do.
// Rules: docs/contracts/cli.md, `mud doctor`.
#include "cli/commands.hpp"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "index/index.hpp"
#include "source/source.hpp"
#include "toolchain/toolchain.hpp"
#include "util/distribution.hpp"
#include "util/fetch.hpp"
#include "util/fs.hpp"
#include "util/git.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/update.hpp"

namespace mud::cli {
namespace {

namespace fs = std::filesystem;

enum class Status { ok, warn, fail };

struct Check {
  Status status = Status::ok;
  std::string name;
  std::string finding;
  std::string fix; // empty: nothing to do
};

std::string tool() { return std::string(names::tool); }

// The first line of what a `<program> --version` prints, without `prefix`, or empty.
std::string version_line(const Command& command, std::string_view prefix) {
  auto printed = capture(command);
  if (!printed || printed->exit_code != 0) {
    return {};
  }
  std::string line = printed->out.substr(0, printed->out.find_first_of("\r\n"));
  if (line.starts_with(prefix)) {
    line.erase(0, prefix.size());
  }
  return line;
}

// The oldest version of each compiler that CMake asks for C++20, mud's default standard. GCC 8 and
// 9 have less of it than 10; docs/compilers.md lists GCC 9 as one that works.
std::optional<std::string> minimum_version(std::string_view id) {
  static const std::map<std::string, std::string, std::less<>> minimum = {
      {"AppleClang", "12"}, {"Clang", "10"}, {"GNU", "8"}, {"MSVC", "19.29"}};
  const auto found = minimum.find(id);
  if (found == minimum.end()) {
    return std::nullopt;
  }
  return found->second;
}

// With `command`, CC or CXX is a command that only an open build takes.
Check compiler_check(const Result<Compiler>& compiler, bool command) {
  if (!compiler) {
    return {Status::fail, "compiler", compiler.error().message, compiler.error().help};
  }
  Check check{Status::ok, "compiler",
              compiler->id + " " + compiler->version + ", " + compiler->cxx.string(), ""};
  if (const auto minimum = minimum_version(compiler->id)) {
    // Only the leading numbers count: "19.44.35211" is compared as written, "21.0.0git" not.
    if (is_version(compiler->version) && compare_versions(compiler->version, *minimum) < 0) {
      check.status = Status::warn;
      check.finding += "; older than " + *minimum + ", the first with C++20, " + tool() +
                       "'s default standard";
      check.fix = "install a newer compiler, or choose one with CXX and CC";
    } else {
      check.finding += "; C++20 needs " + *minimum + " or newer";
    }
  }
  if (command) {
    check.status = Status::warn;
    check.finding += "; CC or CXX holds a command, not only a compiler: a build of a CMake project "
                     "as CMake does it takes that, any other build does not";
    if (check.fix.empty()) {
      check.fix = "for the others, set CC and CXX to the compiler alone";
    }
  }
  return check;
}

#if defined(__APPLE__)
// macOS: the Xcode command line tools, which hold the compiler and the SDK.
Check xcode_check(const Result<Compiler>& compiler) {
  Command command;
  command.program = "/usr/bin/xcode-select";
  command.args = {"-p"};
  auto printed = capture(command);
  if (!printed || printed->exit_code != 0) {
    return {Status::fail, "xcode", "the Xcode command line tools are not installed",
            "xcode-select --install"};
  }
  std::string finding = printed->out.substr(0, printed->out.find_first_of("\r\n"));
  // Where xcode-select was last told they are, which it prints whether they are there or not.
  if (std::error_code error; !fs::is_directory(finding, error)) {
    return {Status::fail, "xcode", finding + " is selected and does not exist",
            developer_tools_help("developer path")};
  }
  if (compiler && !compiler->sdk_version.empty()) {
    finding += ", macOS SDK " + compiler->sdk_version;
  }
  return {Status::ok, "xcode", finding, ""};
}

#endif

#if defined(_WIN32)
// Windows: the Visual Studio install the compiler comes from, and its Windows SDK.
Check visual_studio_check(const Compiler& compiler) {
  std::string finding;
  if (const auto install = compiler.environment.find("VSINSTALLDIR");
      install != compiler.environment.end()) {
    finding = "Visual Studio in " + install->second;
  } else {
    finding = "the compiler is not Visual Studio's";
  }
  if (compiler.sdk_version.empty()) {
    return {Status::fail, "msvc", finding + ", no Windows SDK",
            "add a Windows SDK to Visual Studio with its installer"};
  }
  return {Status::ok, "msvc", finding + ", Windows SDK " + compiler.sdk_version, ""};
}

#endif

Check tool_check(const ToolChoice& choice) {
  if (choice.from_system && !choice.present) {
    return {Status::fail, choice.tool, choice.missing.message, choice.missing.help};
  }
  if (choice.overridden || choice.from_system) {
    // "MUD_CMAKE is set to <value>", or that it is the system's.
    const std::string what = choice.overridden ? choice.variable + " is set to " + choice.value
                                               : "the system's is " + choice.path.string();
    const std::string fix = "point " + choice.variable + " at a " + choice.tool + " executable" +
                            (choice.overridden ? ", or unset it" : "");
    if (!choice.present) {
      return {Status::fail, choice.tool,
              what + ", which is not an executable file", fix};
    }
    Command command;
    command.program = choice.path;
    command.args = {"--version"};
    const std::string version =
        version_line(command, choice.tool == "cmake" ? "cmake version " : "");
    if (version.empty() || version.front() < '0' || version.front() > '9') {
      return {Status::fail, choice.tool,
              what + ", which does not answer `--version` like " +
                  (choice.tool == "cmake" ? "CMake" : "Ninja"),
              fix};
    }
    Check check{Status::ok, choice.tool,
                version + ", " + (choice.overridden ? "from " + choice.variable : "the system's") + ", " +
                    choice.path.string(),
                ""};
    // The generated project, the hook and wrapped mode need CMake 3.28 (interception.md).
    if (choice.tool == "cmake" && is_version(version) && compare_versions(version, "3.28") < 0) {
      check.status = Status::fail;
      check.finding += "; older than 3.28";
      check.fix = "point " + choice.variable + " at CMake 3.28 or newer" +
                  (choice.overridden ? ", or unset it" : "");
    }
    return check;
  }
  if (choice.present) {
    return {Status::ok, choice.tool,
            choice.managed_version + ", managed, " + choice.path.string(), ""};
  }
  return {Status::ok, choice.tool,
          choice.managed_version + ", managed: downloaded by the first build", ""};
}

Check git_check() {
  const std::optional<Command> command = git_command({"--version"});
  if (!command) {
    return {Status::warn, "git", "not found: needed for libraries with a git source",
            git_install_help()};
  }
  const std::string version = version_line(*command, "git version ");
  if (version.empty()) {
    std::string help = "install git again";
#if defined(__APPLE__)
    // The one in /usr/bin runs that of the selected developer tools.
    if (command->program.parent_path() == "/usr/bin") {
      auto said = capture(*command);
      help = developer_tools_help(said ? said->err : "");
    }
#endif
    return {Status::warn, "git",
            command->program.string() + " does not run: needed for libraries with a git source",
            std::move(help)};
  }
  return {Status::ok, "git", version + ", " + command->program.string(), ""};
}

#if defined(_WIN32)
// Windows: Perl, which OpenSSL's build and other `commands` recipes run (backends.md).
Check perl_check() {
  fs::path passed_over;
  const std::optional<fs::path> perl =
      find_program("perl", get_env("PATH").value_or(""), &passed_over);
  if (!perl) {
    return {Status::warn, "perl",
            "not found: needed for libraries built with `commands` on Windows, such as openssl" +
                (passed_over.empty() ? std::string()
                                     : " (" + passed_over.string() + " is MSYS's, not a Windows "
                                       "program)"),
            "winget install StrawberryPerl.StrawberryPerl"};
  }
  return {Status::ok, "perl", perl->string(), ""};
}
#endif

std::string size_text(std::uintmax_t bytes) {
  constexpr const char* units[] = {"bytes", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  std::size_t unit = 0;
  while (value >= 1024 && unit + 1 < std::size(units)) {
    value /= 1024;
    ++unit;
  }
  char text[32];
  std::snprintf(text, sizeof text, unit == 0 ? "%.0f %s" : "%.1f %s", value, units[unit]);
  return text;
}

// The bytes of the regular files under `folder`, symbolic links not followed.
std::uintmax_t size_on_disk(const fs::path& folder) {
  std::uintmax_t total = 0;
  std::error_code error;
  fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied,
                                      error);
  for (; !error && it != fs::recursive_directory_iterator(); it.increment(error)) {
    std::error_code entry_error;
    if (it->is_regular_file(entry_error) && !it->is_symlink(entry_error)) {
      total += it->file_size(entry_error);
    }
  }
  return total;
}

std::string age_text(fs::file_time_type time) {
  const auto days = std::chrono::duration_cast<std::chrono::hours>(
                        fs::file_time_type::clock::now() - time)
                        .count() /
                    24;
  return days <= 0 ? "today" : days == 1 ? "1 day ago" : std::to_string(days) + " days ago";
}

Check home_check() {
  auto home = home_dir();
  if (!home) {
    return {Status::fail, "home", home.error().message, home.error().help};
  }
  std::error_code error;
  const bool made = fs::exists(*home, error);
  // Before the first build, the folder it would be made in.
  fs::path place = *home;
  while (!fs::exists(place, error) && place.has_relative_path()) {
    place = place.parent_path();
  }
  const fs::path probe = place / (".doctor-" + std::to_string(std::chrono::steady_clock::now()
                                                                  .time_since_epoch()
                                                                  .count()));
  if (!write_file(probe, "")) {
    return {Status::fail, "home",
            home->string() + (made ? " is not writable" : " does not exist and cannot be made"),
            "make it writable, or set " + std::string(names::env_home) +
                " to a folder that is"};
  }
  fs::remove(probe, error);
  if (!made) {
    return {Status::ok, "home", home->string() + " does not exist yet: the first build makes it",
            ""};
  }
#ifndef _WIN32
  // What another user made in it stops the first build that needs it, though the folder is writable.
  for (fs::recursive_directory_iterator it(*home, error), end; !error && it != end;
       it.increment(error)) {
    struct stat info {};
    if (::lstat(it->path().c_str(), &info) == 0 && info.st_uid != ::geteuid()) {
      return {Status::fail, "home", it->path().string() + " belongs to another user",
              info.st_uid == 0
                  ? "a mud that ran with sudo made it: `sudo chown -R " +
                        std::to_string(::geteuid()) + " " + home->string() + "` makes it yours"
                  : tool() + "'s folder is for one user: set " + std::string(names::env_home) +
                        " to a folder of your own"};
    }
    if (it.depth() == 1) { // the entries of store/ and src/, not what is in them
      it.disable_recursion_pending();
    }
  }
#endif
  const std::uintmax_t total = size_on_disk(*home);
  return {Status::ok, "home",
          home->string() + ", writable, " + size_text(total) + " (store/ " +
              size_text(size_on_disk(*home / "store")) + ", src/ " +
              size_text(size_on_disk(*home / "src")) + ", tools/ " +
              size_text(size_on_disk(*home / "tools")) + ", build/ " +
              size_text(size_on_disk(*home / "build")) + "); deleting its build/, src/ or store/ frees space, and "
              "builds make again what they need",
          ""};
}

Check index_check() {
  auto index = load_index();
  if (!index) {
    return {Status::fail, "index", index.error().message, index.error().help};
  }
  const std::string count = std::to_string(index->libraries().size()) + " libraries";
  std::error_code error;
  if (const auto registry = get_env(names::env_registry); registry && !registry->empty()) {
    std::optional<fs::file_time_type> newest;
    const fs::path libraries = fs::path(*registry) / "libraries";
    for (fs::recursive_directory_iterator it(libraries, error), end; !error && it != end;
         it.increment(error)) {
      const fs::directory_entry& entry = *it;
      if (entry.path().extension() == ".toml") {
        const fs::file_time_type time = entry.last_write_time(error);
        if (!error && (!newest || time > *newest)) {
          newest = time;
        }
      }
    }
    return {Status::ok, "index",
            "the folder " + std::string(names::env_registry) + " names (" + *registry + "), " +
                count + (newest ? ", last changed " + age_text(*newest) : ""),
            ""};
  }
  const IndexOrigin origin = index_origin(*index);
  if (newer_index_waits() && !origin.passed_over) {
    return {Status::warn, "index",
            (origin.kind == IndexOrigin::Kind::fetched
                 ? "fetched from " + origin.where + " at " + origin.commit.substr(0, 10)
                 : "built into " + tool()) +
                ", " + count + "; the newest one needs a newer " + tool(),
            "update " + tool() + ": " + how_to_update()};
  }
  if (origin.kind == IndexOrigin::Kind::fetched) {
    return {Status::ok, "index",
            "fetched from " + origin.where + " at " + origin.commit.substr(0, 10) + ", " + count +
                (origin.fetched_at ? ", fetched " + age_text(*origin.fetched_at) : "") +
                "; `" + tool() + " index update` fetches it again",
            ""};
  }
  std::string age;
  if (auto self = current_executable()) {
    const fs::file_time_type time = fs::last_write_time(*self, error);
    if (!error) {
      age = ", as old as this " + tool() + " binary: " + age_text(time);
    }
  }
  if (origin.passed_over) {
    return {Status::warn, "index",
            "built into " + tool() + ", " + count + age + "; the fetched index does not load",
            "upgrade " + tool() + ", or `" + tool() + " index update` when the copy is damaged"};
  }
  return {Status::ok, "index", "built into " + tool() + ", " + count + age, ""};
}

// Whether github.com, where the managed tools and most sources come from, answers. Never a
// failure: a project whose sources are fetched builds offline.
Check network_check() {
  const std::optional<fs::path> curl = find_program("curl");
  if (!curl) {
    return {Status::warn, "network", "curl is not installed: " + tool() +
                                         " downloads with it",
            install_help_for("curl", host_os_release())};
  }
  Command command;
  command.program = *curl;
  command.args = {"-sSI", "--max-time", "5", "https://github.com"};
  auto answered = capture_curl(command);
  if (answered && answered->exit_code == 77) { // no certificates to check any server with
    return {Status::warn, "network",
            "curl has no certificates to check a server with: fetching sources and tools needs them",
            install_help_for("ca-certificates", host_os_release())};
  }
  if (answered && answered->exit_code == 60) {
    return {Status::warn, "network", "curl does not trust the certificate that github.com shows here",
            network_help("curl: (60)")};
  }
  if (!answered || answered->exit_code != 0) {
    const std::string reason =
        answered ? answered->err.substr(0, answered->err.find_first_of("\r\n")) : std::string();
    const std::string help = network_help(reason);
    return {Status::warn, "network",
            "github.com does not answer: fetching sources and tools needs the network" +
                (reason.empty() ? std::string() : " (" + reason + ")"),
            (help.empty() ? "check the connection; if you use a proxy, check HTTPS_PROXY too" : help) +
                "; a project whose sources are fetched builds offline"};
  }
  // Git has certificates, a proxy and rewritten addresses (url.<base>.insteadOf) of its own.
  if (git_command({})) {
    const std::string url(names::default_index.substr(0, names::default_index.find('#')));
    if (auto listed = resolve_git(GitRequest{url, "", ""}); !listed) {
      std::string help = network_help(listed.error().message);
      return {Status::warn, "network", "github.com answers curl, but git " + listed.error().message,
              help.empty() ? "`git ls-remote " + url + "` shows what is wrong" : std::move(help)};
    }
  }
  return {Status::ok, "network", "github.com answers", ""};
}

} // namespace

Result<int> doctor_command() {
  // Looked at first: on Windows, compiler detection caches the Visual Studio environment in
  // the per-user folder, and the check reports the folder as the user left it.
  Check home = home_check();
  Result<Compiler> compiler = detect_compiler();
  bool command = false;
  if (!compiler) {
    if (auto open = detect_compiler(/*arguments=*/true)) {
      compiler = std::move(open);
      command = true;
    }
  }
  std::vector<Check> checks;
  checks.push_back(compiler_check(compiler, command));
#if defined(__APPLE__)
  checks.push_back(xcode_check(compiler));
#elif defined(_WIN32)
  // Without a compiler the line above says why. MinGW's has its own headers and libraries.
  if (compiler && compiler->stdlib == "msvc") {
    checks.push_back(visual_studio_check(*compiler));
  }
#endif
  if (auto choices = tool_choices()) {
    for (const ToolChoice& choice : *choices) {
      checks.push_back(tool_check(choice));
    }
  }
  checks.push_back(git_check());
#if defined(_WIN32)
  checks.push_back(perl_check());
#endif
  checks.push_back(std::move(home));
  checks.push_back(index_check());
  checks.push_back(network_check());

  std::string out;
  bool failed = false;
  for (const Check& check : checks) {
    std::string status = check.status == Status::ok     ? "ok"
                         : check.status == Status::warn ? "warn"
                                                        : "fail";
    failed = failed || check.status == Status::fail;
    status.resize(6, ' ');
    std::string name = check.name;
    name.resize(10, ' ');
    out += status + name + check.finding + (check.fix.empty() ? "" : "; fix: " + check.fix) +
           "\n";
  }
  print(out);
  if (failed) {
    return fail("building is not possible until the checks marked `fail` are fixed");
  }
  return 0;
}

} // namespace mud::cli
