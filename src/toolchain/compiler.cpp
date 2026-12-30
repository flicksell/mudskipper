// Compiler detection. See docs/contracts/toolchain.md, "Compiler detection".
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "toolchain/internal.hpp"
#include "util/distribution.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/win32.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// The first line of `text` that is not empty: where a compiler says what went wrong.
std::string first_line(std::string_view text) {
  const std::size_t begin = text.find_first_not_of("\r\n");
  if (begin == std::string_view::npos) {
    return {};
  }
  return std::string(text.substr(begin, text.find_first_of("\r\n", begin) - begin));
}

// Why a compiler run with -v failed: the first line that says "error", the first line when
// none does (-v prints the compiler's version and commands before it).
std::string error_line(std::string_view text) {
  std::size_t begin = 0;
  while (begin < text.size()) {
    const std::size_t end = std::min(text.find('\n', begin), text.size());
    if (const std::string_view line = text.substr(begin, end - begin);
        line.find("error") != std::string_view::npos) {
      return first_line(line);
    }
    begin = end + 1;
  }
  return first_line(text);
}

// What `xcrun <args>` prints on its first line. The error's message is xcrun's own, empty when it
// gave none or is missing, as on a Mac without the developer tools. Clears SDKROOT so a variable
// in the user's environment cannot redirect SDK lookups.
Result<std::string> xcrun(std::vector<std::string> args) {
  Command command;
  command.program = "xcrun";
  command.args = std::move(args);
  command.env["SDKROOT"] = "";
  auto printed = capture(command);
  if (!printed) {
    return fail("");
  }
  std::string line = first_line(printed->out);
  if (printed->exit_code == 0 && !line.empty()) {
    return line;
  }
  std::string why = first_line(printed->err);
  if (constexpr std::string_view prefix = "xcrun: error: "; why.starts_with(prefix)) {
    why.erase(0, prefix.size());
  }
  return fail(std::move(why));
}

// `message`, with what xcrun said about it and what to do about that.
std::unexpected<Error> no_developer_tools(const std::string& message, const std::string& why) {
  return fail(message + (why.empty() ? "" : ": " + why), developer_tools_help(why));
}

std::string host_install_help() {
  return internal::install_help(internal::host_os(), host_os_release());
}

struct Language {
  std::string_view name;       // for messages
  std::string_view variable;   // the environment variable that names the compiler
  std::string_view xcode_tool; // asked of xcrun on macOS
  std::string_view program;    // looked up on PATH on Linux
};

// The compiler that `value`, of CC or CXX, names. With `arguments` it may be a command, as CMake
// takes it: a compiler and its arguments, behind a compiler cache or not (`gcc -m32`,
// `ccache cc`). A word that holds blanks is in quotes.
std::optional<fs::path> named_compiler(const std::string& value, bool arguments) {
  if (auto found = find_program(value); found || !arguments) {
    return found;
  }
  std::vector<std::string> words;
  char quote = 0;
  bool in_word = false;
  for (const char c : value) {
    const bool blank = c == ' ' || c == '\t';
    if (quote == 0 && blank) {
      in_word = false;
      continue;
    }
    if (!in_word) {
      words.emplace_back();
      in_word = true;
    }
    if (c == quote) {
      quote = 0;
    } else if (quote == 0 && (c == '"' || c == '\'')) {
      quote = c;
    } else {
      words.back() += c;
    }
  }
  std::optional<fs::path> found;
  for (const std::string& word : words) {
    if (auto program = find_program(word)) {
      found = std::move(program);
    } else {
      return found;
    }
    const std::string name = found->stem().string();
    if (name != "ccache" && name != "sccache") {
      return found;
    }
  }
  return found;
}

// What to do with a command in CC or CXX, such as `ccache gcc`, where only a program is taken.
std::string script_help(const std::string& value) {
  return value.find(' ') != std::string::npos ? "; for a compiler with arguments or behind a launcher, "
                                       "name a script that runs it"
                                                : "";
}

// The compiler for `language`: from the environment when set, else the system's.
Result<fs::path> locate(const Language& language, bool arguments) {
  if (auto value = get_env(language.variable); value && !value->empty()) {
    if (auto found = named_compiler(*value, arguments)) {
      // On macOS the programs in /usr/bin are small launchers for the selected toolchain. The
      // real compiler is what builds, and its folder is what the leak checks have to allow.
      if (internal::host_os() == Os::macos && found->parent_path() == "/usr/bin") {
        if (auto real = xcrun({"--find", found->filename().string()})) {
          return *real;
        }
      }
      return *found;
    }
    return fail("environment variable " + std::string(language.variable) + " is set to " + *value +
                    ", which is not an executable file",
                "set " + std::string(language.variable) + " to a " + std::string(language.name) +
                    " compiler, or unset it to use the system's" + script_help(*value));
  }
  const std::string missing = "no " + std::string(language.name) + " compiler found";
  if (internal::host_os() == Os::macos) {
    auto found = xcrun({"--find", std::string(language.xcode_tool)});
    if (!found) {
      return no_developer_tools(missing, found.error().message);
    }
    return fs::path(std::move(*found));
  }
  const auto found = find_program(language.program);
  if (!found) {
    return fail(missing, host_install_help());
  }
  return *found;
}

struct MacosSdk {
  fs::path path; // as xcrun gives it
  fs::path sysroot;
  std::string version;
};

// The macOS SDK path (symbolic links resolved) and version. A compiler without an SDK is
// reported as "no compiler found".
Result<MacosSdk> detect_macos_sdk() {
  auto raw_path = xcrun({"--show-sdk-path"});
  auto version = xcrun({"--show-sdk-version"});
  if (!raw_path || !version) {
    return no_developer_tools("no compiler found: macOS SDK not found",
                              (raw_path ? version : raw_path).error().message);
  }
  std::error_code error;
  fs::path resolved = fs::canonical(*raw_path, error);
  if (error || !fs::is_directory(resolved, error) || error) {
    return fail("no compiler found: macOS SDK not found", host_install_help());
  }
  return MacosSdk{fs::path(*raw_path), std::move(resolved), std::move(*version)};
}

// Runs the C++ compiler in `environment` (the clean build environment) to learn what it is.
Result<Compiler> identify_cxx(const fs::path& cxx, const fs::path& sysroot,
                              const std::map<std::string, std::string>& environment) {
  Command probe;
  probe.program = cxx;
  // Every predefined macro, plus those of a standard library header: the library says which
  // one it is there. The source is the empty standard input.
  // -v lists the folders it searches, on standard error.
  probe.args = {"-v", "-x", "c++", "-dM", "-E", "-include", "cstddef", "-"};
  // -include looks in the working directory first. The compiler's own folder is the one place
  // where a file of that name is no less trusted than the compiler.
  probe.cwd = cxx.parent_path();
  probe.base_env = environment;
  if (!sysroot.empty()) {
    // Apple's compilers find the standard library only inside an SDK. CMake passes them one
    // when it builds; a compiler run directly has to be told.
    probe.env["SDKROOT"] = sysroot.string();
    // The deployment target the builds use, so that the macros (some of libc++'s follow it)
    // are the same on every update of this macOS release.
    if (const auto target = internal::deployment_target()) {
      probe.env["MACOSX_DEPLOYMENT_TARGET"] = *target;
    }
  }
  auto printed = capture(probe);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  const std::string failure = "cannot identify the compiler " + cxx.string() + ": ";
  if (printed->exit_code != 0) {
    const std::string reason = error_line(printed->err);
    return fail(failure +
                (reason.empty() ? "exit code " + std::to_string(printed->exit_code) : reason));
  }
  auto compiler = internal::parse_compiler_macros(printed->out);
  if (!compiler) {
    return fail(failure + compiler.error().message);
  }
  compiler->macros = internal::macros_hash(printed->out);
  if (internal::host_os() != Os::windows) {
    compiler->cxx = cxx;
    auto verbose = internal::parse_verbose(printed->err);
    compiler->include_dirs = std::move(verbose.include_dirs);
    const Os os = internal::host_os();
    compiler->ar = internal::archiver_tool("ar", os, *compiler, verbose.installed_dir, environment);
    compiler->ranlib =
        internal::archiver_tool("ranlib", os, *compiler, verbose.installed_dir, environment);
  }
  return compiler;
}

// Runs the C compiler in `environment` (the clean build environment) to learn what it is.
Result<internal::CCompilerInfo> identify_c(const fs::path& cc, const fs::path& sysroot,
                                           const std::map<std::string, std::string>& environment) {
  Command probe;
  probe.program = cc;
  probe.args = {"-v", "-x", "c", "-dM", "-E", "-"};
  probe.cwd = cc.parent_path();
  probe.base_env = environment;
  if (!sysroot.empty()) {
    probe.env["SDKROOT"] = sysroot.string();
    if (const auto target = internal::deployment_target()) {
      probe.env["MACOSX_DEPLOYMENT_TARGET"] = *target;
    }
  }
  auto printed = capture(probe);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  const std::string failure = "cannot identify the compiler " + cc.string() + ": ";
  if (printed->exit_code != 0) {
    const std::string reason = error_line(printed->err);
    return fail(failure +
                (reason.empty() ? "exit code " + std::to_string(printed->exit_code) : reason));
  }
  auto info = internal::parse_c_compiler_macros(printed->out);
  if (!info) {
    return fail(failure + info.error().message);
  }
  info->macros = internal::macros_hash(printed->out);
  info->include_dirs = internal::parse_verbose(printed->err).include_dirs;
  return info;
}

// Lines of "#define NAME VALUE". A macro with parameters keeps them in its name here, so it
// matches none of the names asked for below.
std::map<std::string_view, std::string_view> parse_defines(std::string_view macros) {
  std::map<std::string_view, std::string_view> defined;
  while (!macros.empty()) {
    std::string_view line = macros.substr(0, macros.find('\n'));
    macros.remove_prefix(std::min(line.size() + 1, macros.size()));
    constexpr std::string_view define = "#define ";
    if (!line.starts_with(define)) {
      continue;
    }
    line.remove_prefix(define.size());
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    const std::size_t space = line.find(' ');
    defined.emplace(line.substr(0, space),
                    space == std::string_view::npos ? "" : line.substr(space + 1));
  }
  return defined;
}

Result<internal::CCompilerInfo>
parse_identity(const std::map<std::string_view, std::string_view>& defined) {
  // "21.0.0" from three macros that each hold one number.
  const auto version = [&](std::string_view major, std::string_view minor,
                           std::string_view patch) {
    std::string text;
    for (const std::string_view name : {major, minor, patch}) {
      const auto macro = defined.find(name);
      if (macro == defined.end() || macro->second.empty() ||
          macro->second.find_first_not_of("0123456789") != std::string_view::npos) {
        return std::string();
      }
      text += (text.empty() ? "" : ".") + std::string(macro->second);
    }
    return text;
  };

  internal::CCompilerInfo info;
  // The probe is a GCC-style command line, so whatever answered it has that front end.
  info.frontend = "gnu";
  if (defined.contains("__clang__")) {
    // Clang also defines __GNUC__, so it is asked about first.
    info.id = defined.contains("__apple_build_version__") ? "AppleClang" : "Clang";
    info.version = version("__clang_major__", "__clang_minor__", "__clang_patchlevel__");
  } else if (defined.contains("__GNUC__")) {
    info.id = "GNU";
    info.version = version("__GNUC__", "__GNUC_MINOR__", "__GNUC_PATCHLEVEL__");
  } else {
    return fail("it is neither Clang nor GCC");
  }
  if (info.version.empty()) {
    return fail("it does not report its version");
  }
  return info;
}


// ---------------------------------------------------------------------------- Windows

// The processor of this machine, as Visual Studio names it.
std::string msvc_host() { return internal::host_arch() == Arch::arm64 ? "arm64" : "x64"; }

// The Visual Studio install with the C++ tools that build for `target` (internal::msvc_target),
// from vswhere: the one at `wanted` when that is given and installed, else the newest.
Result<internal::VisualStudio> find_visual_studio(const fs::path* wanted,
                                                  const std::string& target) {
  const auto program_files = get_env("ProgramFiles(x86)");
  const fs::path vswhere = fs::path(program_files.value_or("C:\\Program Files (x86)")) /
                           "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
  std::error_code ignored;
  if (!fs::is_regular_file(vswhere, ignored)) {
    return fail("no C++ compiler found: Visual Studio is not installed", host_install_help());
  }
  Command command;
  command.program = vswhere;
  // -sort lists every complete install, newest first; -latest only the first of them.
  command.args = {wanted ? "-sort" : "-latest",
                  "-products",
                  "*",
                  "-requires",
                  target == "arm64"
                      ? "Microsoft.VisualStudio.Component.VC.Tools.ARM64"
                      : "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                  "-format",
                  "json",
                  "-utf8",
                  "-nologo"};
  auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  if (printed->exit_code != 0) {
    return fail("cannot ask vswhere for Visual Studio: " + first_line(printed->err));
  }
  auto found = internal::parse_vswhere_all(printed->out);
  if (found.empty() && target != msvc_host()) {
    return fail("no C++ compiler found: no Visual Studio install has the C++ tools for " + target,
                "add the MSVC build tools for " + target + " with the Visual Studio Installer");
  }
  if (found.empty()) {
    // An install without them is added to: winget does nothing for a package that is there.
    command.args = {"-latest", "-products", "*", "-format", "json", "-utf8", "-nologo"};
    const auto any = capture(command);
    if (any && any->exit_code == 0) {
      if (const auto studio = internal::parse_vswhere(any->out)) {
        return fail("no C++ compiler found: Visual Studio in " + studio->path.string() +
                        " has no C++ tools",
                    "open the Visual Studio Installer, choose Modify, and add the workload "
                    "`Desktop development with C++`");
      }
    }
    return fail("no C++ compiler found: Visual Studio is not installed", host_install_help());
  }
  if (wanted) {
    for (const internal::VisualStudio& studio : found) {
      if (internal::same_folder(studio.path, *wanted)) {
        return studio;
      }
    }
  }
  return found.front();
}

// The folders of the base environment's PATH: the system's, then Windows PowerShell's.
std::string system_folders() {
  const std::string root = get_env("SystemRoot").value_or("C:\\Windows");
  return root + "\\System32;" + root + ";" + root + "\\System32\\Wbem";
}
std::string powershell_folder() {
  return get_env("SystemRoot").value_or("C:\\Windows") + "\\System32\\WindowsPowerShell\\v1.0\\";
}

// Runs vcvarsall.bat once and returns the environment it leaves behind. `toolset` is an MSVC
// toolset version to set up instead of the install's default (vcvarsall's -vcvars_ver), or
// empty. The compiler it sets up builds for `target`.
Result<std::map<std::string, std::string>> capture_vcvars(const internal::VisualStudio& studio,
                                                          const std::string& toolset,
                                                          const std::string& target) {
  const fs::path vcvarsall = studio.path / "VC" / "Auxiliary" / "Build" / "vcvarsall.bat";
  std::error_code ignored;
  if (!fs::is_regular_file(vcvarsall, ignored)) {
    return fail("no C++ compiler found: " + vcvarsall.string() + " is missing",
                host_install_help());
  }
  Command command;
  command.program =
      fs::path(get_env("SystemRoot").value_or("C:\\Windows")) / "System32" / "cmd.exe";
  // /u: `set` writes UTF-16, so that no character is lost to a code page. /s: cmd strips the
  // outer quotes and keeps the rest of the line as it is.
  command.args = {"/d", "/s", "/u", "/c",
                  "\"\"" + vcvarsall.string() + "\" " + msvc_host() +
                      (target == msvc_host() ? "" : "_" + target) +
                      (toolset.empty() ? "" : " -vcvars_ver=" + toolset) + " >nul && set\""};
  // vcvarsall.bat runs Visual Studio's vcpkg-init.cmd, which starts PowerShell on a script that
  // takes up to half a minute and sets nothing a compiler uses. With no PowerShell on PATH it
  // stops at once. PowerShell's folder is put back into the captured PATH below.
  auto base = internal::windows_base_environment();
  base["PATH"] = system_folders();
  command.base_env = std::move(base);
  auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  auto environment = internal::parse_set_output(internal::utf16le_to_utf8(printed->out));
  if (const auto path = environment.find("PATH"); path != environment.end()) {
    const std::string folders = system_folders();
    const std::size_t at = path->second.find(folders);
    path->second.insert(at == std::string::npos ? path->second.size() : at + folders.size(),
                        ";" + powershell_folder());
  }
  if (printed->exit_code != 0 || !environment.contains("INCLUDE") ||
      !environment.contains("VCToolsInstallDir")) {
    const std::string reason = first_line(printed->err + printed->out);
    return fail("cannot set up the environment of Visual Studio in " + studio.path.string() +
                    (toolset.empty() ? "" : " for the MSVC toolset " + toolset) +
                    ": vcvarsall.bat " +
                    (reason.empty() ? "exited with " + std::to_string(printed->exit_code)
                                    : "failed: " + reason),
                "repair the C++ workload with the Visual Studio Installer");
  }
  return environment;
}

// The file an environment of Visual Studio is kept in.
Result<fs::path> msvc_environment_file(const std::string& id) {
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  return *home / "toolchain" / ("msvc-" + id + ".json");
}

// What an earlier run kept there. Nothing when that is gone, or what it names is.
std::optional<std::map<std::string, std::string>> read_msvc_environment(const fs::path& file) {
  const auto text = read_file(file);
  if (!text) {
    return std::nullopt;
  }
  const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) {
    return std::nullopt;
  }
  std::map<std::string, std::string> environment;
  for (const auto& [name, value] : json.items()) {
    if (value.is_string()) {
      environment[name] = value.get<std::string>();
    }
  }
  if (!internal::msvc_environment_stands(environment)) {
    return std::nullopt;
  }
  return environment;
}

// The same with the Windows SDKs of this machine.
std::string msvc_environment_id(const internal::VisualStudio& studio, const std::string& toolset,
                                const std::string& target) {
  return internal::msvc_environment_id(studio, toolset,
                                       internal::windows_sdks(internal::windows_kits()), target);
}

// The environment of `studio` (with `toolset`, when not empty) that builds for `target`, from
// <home>/toolchain/msvc-<id>.json when an earlier run captured it, else captured now and saved
// there. What it says of the user is of this run: that one may have been another user's, or have
// had another folder for temporary files, which the compiler cannot do without.
Result<std::map<std::string, std::string>> msvc_environment(const internal::VisualStudio& studio,
                                                            const std::string& toolset,
                                                            const std::string& target) {
  const auto cache = msvc_environment_file(msvc_environment_id(studio, toolset, target));
  if (!cache) {
    return std::unexpected(cache.error());
  }
  if (auto kept = read_msvc_environment(*cache)) {
    return internal::for_this_user(std::move(*kept));
  }
  auto environment = capture_vcvars(studio, toolset, target);
  if (!environment) {
    return std::unexpected(environment.error());
  }
  const nlohmann::json json(*environment);
  if (auto written = write_file(*cache, json.dump(2, ' ', false,
                                                  nlohmann::json::error_handler_t::replace) +
                                           "\n");
      !written) {
    return std::unexpected(written.error());
  }
  return environment;
}

// `environment` with `folder` added at the end of its PATH, unless PATH already holds it. A
// GCC-style compiler on Windows runs programs and loads DLLs from its own folder (MinGW's
// cc1plus.exe needs libgmp, libmpfr and zlib from there).
std::map<std::string, std::string> with_folder_on_path(std::map<std::string, std::string> environment,
                                                       const fs::path& folder) {
  std::string* path = nullptr;
  for (auto& [name, value] : environment) {
    if (name.size() == 4 && (name[0] | 0x20) == 'p' && (name[1] | 0x20) == 'a' &&
        (name[2] | 0x20) == 't' && (name[3] | 0x20) == 'h') {
      path = &value;
    }
  }
  if (path == nullptr) {
    path = &environment["PATH"];
  }
  const std::string added = folder.string();
  std::size_t begin = 0;
  while (begin <= path->size()) {
    const std::size_t end = std::min(path->find(';', begin), path->size());
    if (end > begin && internal::same_folder(path->substr(begin, end - begin), folder)) {
      return environment;
    }
    begin = end + 1;
  }
  if (!path->empty() && !path->ends_with(';')) {
    *path += ';';
  }
  *path += added;
  return environment;
}

// What cl.exe or clang-cl prints preprocessing the probe file.
Result<Captured> run_msvc_probe(const fs::path& compiler, bool cxx,
                                const std::map<std::string, std::string>& env) {
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  const fs::path probe = *home / "toolchain" / "msvc-probe.c";
  if (auto written = write_file_if_changed(probe, internal::msvc_probe); !written) {
    return std::unexpected(written.error());
  }
  Command command;
  command.program = compiler;
  command.args = {"/nologo", "/EP", cxx ? "/TP" : "/TC", probe.string()};
  command.base_env = env;
  return capture(command);
}

// Learns what a compiler on Windows is, by running it: first with cl's command line (cl.exe,
// clang-cl), then, when it rejects that, the GCC way (MinGW's GCC, Clang's own driver). The
// standard library is "msvc" for an MSVC-style compiler; the C fields are left empty.
Result<Compiler> identify_windows(const fs::path& compiler, bool cxx,
                                  const std::map<std::string, std::string>& environment) {
  const std::string failure = "cannot identify the compiler " + compiler.string() + ": ";
  auto printed = run_msvc_probe(compiler, cxx, environment);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  if (printed->exit_code == 0) {
    auto info = internal::parse_msvc_probe(printed->out);
    if (!info) {
      return fail(failure + info.error().message);
    }
    Compiler identified;
    identified.id = std::move(info->id);
    identified.version = std::move(info->version);
    identified.frontend = std::move(info->frontend);
    identified.stdlib = "msvc";
    identified.macros = internal::macros_hash(printed->out);
    return identified;
  }
  std::string reason = first_line(printed->err + printed->out);
  if (reason.empty()) {
    reason = "exit code " + std::to_string(printed->exit_code);
  }
  Result<Compiler> gnu = Compiler{};
  if (cxx) {
    gnu = identify_cxx(compiler, {}, environment);
  } else if (auto info = identify_c(compiler, {}, environment)) {
    gnu->id = std::move(info->id);
    gnu->version = std::move(info->version);
    gnu->frontend = std::move(info->frontend);
    gnu->macros = std::move(info->macros);
  } else {
    gnu = std::unexpected(info.error());
  }
  if (gnu) {
    return gnu;
  }
  std::string gnu_reason = gnu.error().message;
  if (gnu_reason.starts_with(failure)) {
    gnu_reason.erase(0, failure.size());
  }
  return fail(failure + reason +
              (gnu_reason == reason ? "" : "; asked the GCC way: " + gnu_reason));
}

// CC or CXX when set: the compiler it names. Nothing when unset.
Result<std::optional<fs::path>> named_windows_compiler(const Language& language, bool arguments) {
  if (auto value = get_env(language.variable); value && !value->empty()) {
    if (auto found = named_compiler(*value, arguments)) {
      return std::optional<fs::path>(*found);
    }
    return fail("environment variable " + std::string(language.variable) + " is set to " + *value +
                    ", which is not an executable file",
                "set " + std::string(language.variable) + " to a " + std::string(language.name) +
                    " compiler, or unset it to use Visual Studio's" + script_help(*value));
  }
  return std::optional<fs::path>();
}

// Visual Studio's cl.exe in its captured environment, the one that builds for `target`.
Result<fs::path> visual_studio_cl(const Language& language,
                                  const std::map<std::string, std::string>& env,
                                  const std::string& target) {
  const auto tools = env.find("VCToolsInstallDir");
  const fs::path cl = fs::path(tools == env.end() ? "" : tools->second) / "bin" /
                      ("Host" + msvc_host()) / target / "cl.exe";
  std::error_code ignored;
  if (!fs::is_regular_file(cl, ignored)) {
    return fail("no " + std::string(language.name) + " compiler found: " + cl.string() +
                    " is missing",
                host_install_help());
  }
  return cl;
}

// The version of the Windows SDK that `environment`, Visual Studio's, names (`10.0.26100.0\`).
std::string windows_sdk_version(const std::map<std::string, std::string>& environment) {
  const auto sdk = environment.find("WindowsSDKVersion");
  std::string version = sdk == environment.end() ? std::string() : sdk->second;
  while (version.ends_with('\\') || version.ends_with('/')) {
    version.pop_back();
  }
  return version;
}

Result<Compiler> detect_windows_compiler(bool arguments) {
  const Language cxx_language{"C++", "CXX", "", ""};
  const Language c_language{"C", "CC", "", ""};
  auto named_cxx = named_windows_compiler(cxx_language, arguments);
  if (!named_cxx) {
    return std::unexpected(named_cxx.error());
  }
  auto named_cc = named_windows_compiler(c_language, arguments);
  if (!named_cc) {
    return std::unexpected(named_cc.error());
  }
  // A cl.exe that CXX or CC names inside a Visual Studio install runs in the environment of
  // its own install and toolset, not of the newest.
  std::optional<internal::MsvcToolset> toolset;
  for (const std::optional<fs::path>* named : {&*named_cxx, &*named_cc}) {
    if (*named && !toolset) {
      toolset = internal::msvc_toolset_of(**named);
    }
  }
  // Visual Studio's environment. A compiler that targets MinGW does without it, so a missing
  // Visual Studio is an error only once the C++ compiler turns out to need it.
  std::optional<std::map<std::string, std::string>> msvc;
  auto studio = find_visual_studio(toolset ? &toolset->studio : nullptr, msvc_host());
  if (studio) {
    auto environment =
        msvc_environment(*studio, toolset ? toolset->version : std::string(), msvc_host());
    if (!environment) {
      return std::unexpected(environment.error());
    }
    msvc = std::move(*environment);
  } else if (!*named_cxx) {
    Error error = studio.error();
    if (const auto gcc = find_program("g++")) {
      error.help += "; or build with " + gcc->string() + ": set CC to gcc and CXX to g++";
    }
    return std::unexpected(std::move(error));
  }

  fs::path cxx;
  if (*named_cxx) {
    cxx = **named_cxx;
  } else {
    auto cl = visual_studio_cl(cxx_language, *msvc, msvc_host());
    if (!cl) {
      return std::unexpected(cl.error());
    }
    cxx = std::move(*cl);
  }
  const auto base = msvc ? *msvc : internal::windows_base_environment();
  auto compiler = identify_windows(cxx, true, with_folder_on_path(base, cxx.parent_path()));
  if (!compiler && !msvc && compiler.error().message.find("-windows-msvc") != std::string::npos) {
    return std::unexpected(studio.error()); // Clang's own driver, which finds no headers
  }
  if (!compiler) {
    return std::unexpected(compiler.error());
  }
  // cl.exe, clang-cl and Clang's own driver targeting MSVC use MSVC's library, headers and
  // linker, which only Visual Studio's environment gives them.
  const bool uses_msvc = compiler->stdlib == "msvc";
  if (uses_msvc && !msvc) {
    return std::unexpected(studio.error());
  }
  std::map<std::string, std::string> environment =
      uses_msvc ? *msvc : internal::windows_base_environment();
  if (compiler->frontend == "gnu") {
    environment = with_folder_on_path(std::move(environment), cxx.parent_path());
  }

  fs::path cc;
  if (*named_cc) {
    cc = **named_cc;
  } else if (compiler->frontend == "gnu") {
    // The C driver beside a GCC-style C++ driver: gcc.exe beside g++.exe, clang.exe beside
    // clang++.exe.
    const auto c_driver = internal::c_driver_beside(cxx);
    std::error_code ignored;
    if (!c_driver || !fs::is_regular_file(*c_driver, ignored)) {
      return fail("no C compiler found beside " + cxx.string(),
                  "set CC to the C compiler that goes with it");
    }
    cc = *c_driver;
  } else {
    auto cl = visual_studio_cl(c_language, environment, msvc_host());
    if (!cl) {
      return std::unexpected(cl.error());
    }
    cc = std::move(*cl);
  }
  auto c_info = identify_windows(cc, false, with_folder_on_path(environment, cc.parent_path()));
  if (!c_info) {
    return std::unexpected(c_info.error());
  }
  if (c_info->frontend == "gnu") {
    environment = with_folder_on_path(std::move(environment), cc.parent_path());
  }
  compiler->cc = std::move(cc);
  compiler->cxx = std::move(cxx);
  compiler->c_id = std::move(c_info->id);
  compiler->c_version = std::move(c_info->version);
  compiler->c_frontend = std::move(c_info->frontend);
  compiler->c_macros = std::move(c_info->macros);
  if (uses_msvc) {
    if (compiler->frontend == "msvc" && compiler->c_frontend == "msvc") {
      compiler->environment_id =
          msvc_environment_id(*studio, toolset ? toolset->version : std::string(), msvc_host());
    }
    compiler->sdk_version = windows_sdk_version(environment);
  }
  compiler->environment = std::move(environment);
  return compiler;
}

// The first item of a compiler as a toolchain file writes it, which may have arguments after it.
std::string first_item(const std::string& list) { return list.substr(0, list.find(';')); }

// Whether `compiler`, a path or a name, is one with cl's command line: `cl` or `clang-cl`.
bool named_like_cl(const std::string& compiler) {
  std::string stem = fs::path(compiler).stem().string();
  std::transform(stem.begin(), stem.end(), stem.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return stem == "cl" || stem == "clang-cl";
}

} // namespace

std::string internal::msvc_target(std::string_view processor) {
  std::string name(processor);
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  for (const auto& [known, target] :
       {std::pair{"arm64", "arm64"}, std::pair{"aarch64", "arm64"}, std::pair{"amd64", "x64"},
        std::pair{"x86_64", "x64"}, std::pair{"x64", "x64"}, std::pair{"x86", "x86"},
        std::pair{"i386", "x86"}, std::pair{"i686", "x86"}, std::pair{"win32", "x86"}}) {
    if (name == known) {
      return target;
    }
  }
  return {};
}

std::map<std::string, std::string>
target_environment(const std::vector<fs::path>& compilers) {
  std::map<std::string, std::string> environment = internal::windows_base_environment();
  for (const fs::path& compiler : compilers) {
    if (compiler.is_absolute()) {
      environment = with_folder_on_path(std::move(environment), compiler.parent_path());
    }
  }
  return environment;
}

Result<Compiler> internal::windows_target_compiler(const NamedTarget& named,
                                                   const Compiler* host) {
  const std::string cc = first_item(named.cc);
  const std::string cxx = first_item(named.cxx);
  const std::string& compiler = cxx.empty() ? cc : cxx;
  std::string system = named.system;
  std::transform(system.begin(), system.end(), system.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  const bool windows = system.empty() || system.starts_with("windows");
  Compiler out;
  std::vector<fs::path> folders; // of compilers that are not Visual Studio's
  bool visual_studio = compiler.empty() ? windows : named_like_cl(compiler);
  if (!visual_studio && !compiler.empty()) {
    for (const std::string& one : {cc, cxx}) {
      if (const auto found = one.empty() ? std::nullopt : find_program(one)) {
        folders.push_back(*found);
      } else if (fs::path(one).is_absolute()) { // a script: `emcc.bat`
        folders.emplace_back(one);
      }
    }
    if (windows) {
      // MinGW's GCC does without Visual Studio, and Clang's own driver may be for either.
      const auto found = find_program(compiler);
      const auto identified =
          found ? identify_windows(*found, !cxx.empty(), target_environment(folders))
                : Result<Compiler>(Compiler{});
      visual_studio = identified && identified->stdlib == "msvc";
    }
  }
  if (!visual_studio) {
    out.environment = target_environment(folders);
    return out;
  }

  std::string target = msvc_target(named.processor);
  const auto toolset = msvc_toolset_of(compiler);
  if (named.processor.empty()) {
    // A cl.exe is for the processor its folder names: `bin/Hostx64/arm64`.
    target = toolset ? msvc_target(fs::path(compiler).parent_path().filename().string()) : "";
    if (target.empty()) {
      target = msvc_host();
    }
  } else if (target.empty()) {
    return fail("Visual Studio has no compiler for the processor " + named.processor,
                "CMAKE_SYSTEM_PROCESSOR of a build for Windows is one of ARM64, AMD64 and x86",
                exit_usage);
  }
  if (compiler.empty() && target == msvc_host() && host != nullptr) {
    return *host;
  }
  auto studio = find_visual_studio(toolset ? &toolset->studio : nullptr, target);
  if (!studio) {
    return std::unexpected(studio.error());
  }
  const std::string version = toolset ? toolset->version : std::string();
  auto environment = msvc_environment(*studio, version, target);
  if (!environment) {
    return std::unexpected(environment.error());
  }
  auto cl = visual_studio_cl(Language{"C++", "CXX", "", ""}, *environment, target);
  if (!cl) {
    return std::unexpected(cl.error());
  }
  out.cc = *cl;
  out.cxx = std::move(*cl);
  out.sdk_version = windows_sdk_version(*environment);
  out.environment = std::move(*environment);
  if (folders.empty()) {
    out.environment_id = mud::msvc_environment_id(*studio, version, target);
  }
  for (const fs::path& path : folders) {
    out.environment = with_folder_on_path(std::move(out.environment), path.parent_path());
  }
  return out;
}

Result<std::string> internal::msvc_macros(const fs::path& compiler, bool cxx,
                                          const std::map<std::string, std::string>& environment) {
  auto printed = run_msvc_probe(compiler, cxx, environment);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  return printed->exit_code == 0 ? macros_hash(printed->out) : std::string();
}

// The environment vcvarsall.bat is run in: the system's folders and the user's own, and
// nothing that could steer a build.
std::map<std::string, std::string> internal::windows_base_environment() {
  std::map<std::string, std::string> environment;
  for (const std::string_view name :
       {"SystemRoot", "SystemDrive", "windir", "ComSpec", "PATHEXT", "OS", "TEMP", "TMP",
        "USERPROFILE", "USERNAME", "USERDOMAIN", "HOMEDRIVE", "HOMEPATH", "APPDATA",
        "LOCALAPPDATA", "ProgramData", "ALLUSERSPROFILE", "PUBLIC", "ProgramFiles",
        "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles", "CommonProgramFiles(x86)",
        "CommonProgramW6432", "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE",
        "PROCESSOR_IDENTIFIER", "PROCESSOR_LEVEL", "PROCESSOR_REVISION", "COMPUTERNAME"}) {
    if (auto value = get_env(name); value && !value->empty()) {
      environment.emplace(std::string(name), std::move(*value));
    }
  }
  environment["PATH"] = system_folders() + ";" + powershell_folder();
  // vcvarsall.bat otherwise starts a telemetry program on every run.
  environment["VSCMD_SKIP_SENDTELEMETRY"] = "1";
  return environment;
}

std::map<std::string, std::string>
internal::for_this_user(std::map<std::string, std::string> environment) {
  auto own = windows_base_environment();
  own.erase("PATH");
  for (auto& [name, value] : own) {
    environment[name] = std::move(value);
  }
  return environment;
}

std::vector<internal::VisualStudio> internal::parse_vswhere_all(std::string_view json_text) {
  std::vector<VisualStudio> found;
  const nlohmann::json json = nlohmann::json::parse(json_text, nullptr, false);
  if (!json.is_array()) {
    return found;
  }
  for (const nlohmann::json& install : json) {
    if (!install.is_object()) {
      continue;
    }
    const auto path = install.find("installationPath");
    const auto version = install.find("installationVersion");
    if (path != install.end() && path->is_string() && version != install.end() &&
        version->is_string()) {
      found.push_back({fs::path(path->get<std::string>()), version->get<std::string>()});
    }
  }
  return found;
}

Result<internal::VisualStudio> internal::parse_vswhere(std::string_view json_text) {
  std::vector<VisualStudio> found = parse_vswhere_all(json_text);
  if (found.empty()) {
    return fail("vswhere reported no Visual Studio install");
  }
  return std::move(found.front());
}

bool internal::same_folder(const fs::path& a, const fs::path& b) {
  const auto normal = [](const fs::path& path) {
    std::string text = path.lexically_normal().generic_string();
    while (text.size() > 1 && text.ends_with('/')) {
      text.pop_back();
    }
    if (host_os() == Os::windows) {
      for (char& c : text) {
        if (c >= 'A' && c <= 'Z') {
          c = static_cast<char>(c - 'A' + 'a');
        }
      }
    }
    return text;
  };
  return normal(a) == normal(b);
}

std::optional<internal::MsvcToolset> internal::msvc_toolset_of(const fs::path& compiler) {
  const auto is = [](const fs::path& part, std::string_view name) {
    const std::string text = part.string();
    return text.size() == name.size() &&
           std::equal(text.begin(), text.end(), name.begin(), [](char a, char b) {
             return (a >= 'A' && a <= 'Z' ? static_cast<char>(a - 'A' + 'a') : a) == b;
           });
  };
  const std::vector<fs::path> parts(compiler.begin(), compiler.end());
  for (std::size_t i = parts.size(); i-- > 0;) {
    if (i + 4 < parts.size() && is(parts[i], "vc") && is(parts[i + 1], "tools") &&
        is(parts[i + 2], "msvc") && is(parts[i + 4], "bin") && i > 0) {
      fs::path studio;
      for (std::size_t j = 0; j < i; ++j) {
        studio /= parts[j];
      }
      return MsvcToolset{std::move(studio), parts[i + 3].string()};
    }
  }
  return std::nullopt;
}

std::optional<fs::path> internal::c_driver_beside(const fs::path& cxx) {
  std::string name = cxx.filename().string();
  for (const auto& [from, to] : {std::pair<std::string_view, std::string_view>{"clang++", "clang"},
                                 {"g++", "gcc"},
                                 {"c++", "cc"}}) {
    if (const std::size_t at = name.rfind(from); at != std::string::npos) {
      name.replace(at, from.size(), to);
      return cxx.parent_path() / name;
    }
  }
  return std::nullopt;
}

bool internal::msvc_environment_stands(const std::map<std::string, std::string>& environment) {
  const auto value = [&](const char* name) {
    const auto it = environment.find(name);
    return it == environment.end() ? std::string() : it->second;
  };
  const std::string version = windows_sdk_version(environment);
  std::error_code ignored;
  return fs::is_directory(value("VCToolsInstallDir"), ignored) && !version.empty() &&
         fs::is_regular_file(fs::path(value("WindowsSdkDir")) / "Include" / version / "um" /
                                 "Windows.h",
                             ignored);
}

std::vector<std::string> internal::windows_sdks(const fs::path& kits) {
  std::vector<std::string> versions;
  std::error_code error;
  for (fs::directory_iterator it(kits / "Include", error), end; !error && it != end;
       it.increment(error)) {
    std::error_code ignored;
    if (fs::is_regular_file(it->path() / "um" / "Windows.h", ignored)) {
      versions.push_back(it->path().filename().string());
    }
  }
  std::ranges::sort(versions);
  return versions;
}

fs::path internal::windows_kits() {
#ifdef _WIN32
  if (const std::string recorded = win32::machine_registry_text(
          "SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", "KitsRoot10");
      !recorded.empty()) {
    return win32::wide(recorded);
  }
#endif
  return fs::path(get_env("ProgramFiles(x86)").value_or("C:\\Program Files (x86)")) /
         "Windows Kits" / "10";
}

std::string internal::msvc_environment_id(const VisualStudio& studio, const std::string& toolset,
                                          const std::vector<std::string>& sdks,
                                          const std::string& target) {
  std::string text = studio.path.string() + '\n' + studio.version + '\n' + msvc_host() +
                     (target.empty() || target == msvc_host() ? "" : "_" + target) + '\n' + toolset;
  for (const std::string& sdk : sdks) {
    text += '\n' + sdk;
  }
  return sha256_hex(text).substr(0, 16);
}

std::map<std::string, std::string> internal::parse_set_output(std::string_view text) {
  std::map<std::string, std::string> environment;
  while (!text.empty()) {
    std::string_view line = text.substr(0, text.find('\n'));
    text.remove_prefix(std::min(line.size() + 1, text.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    // A name that starts with '=' is one of the hidden per-drive folders, not a variable.
    const std::size_t equals = line.find('=');
    if (equals != std::string_view::npos && equals > 0) {
      environment[std::string(line.substr(0, equals))] = std::string(line.substr(equals + 1));
    }
  }
  return environment;
}

std::string internal::utf16le_to_utf8(std::string_view bytes) {
  std::string text;
  const auto unit = [&](std::size_t index) {
    return static_cast<char32_t>(static_cast<unsigned char>(bytes[2 * index]) |
                                 static_cast<unsigned char>(bytes[2 * index + 1]) << 8);
  };
  const std::size_t count = bytes.size() / 2;
  for (std::size_t i = 0; i < count; ++i) {
    char32_t c = unit(i);
    if (c >= 0xd800 && c < 0xdc00 && i + 1 < count && unit(i + 1) >= 0xdc00 &&
        unit(i + 1) < 0xe000) {
      c = 0x10000 + ((c - 0xd800) << 10) + (unit(i + 1) - 0xdc00);
      ++i;
    } else if (c >= 0xd800 && c < 0xe000) {
      c = 0xfffd; // a surrogate without its pair
    }
    if (c < 0x80) {
      text += static_cast<char>(c);
    } else if (c < 0x800) {
      text += static_cast<char>(0xc0 | (c >> 6));
      text += static_cast<char>(0x80 | (c & 0x3f));
    } else if (c < 0x10000) {
      text += static_cast<char>(0xe0 | (c >> 12));
      text += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      text += static_cast<char>(0x80 | (c & 0x3f));
    } else {
      text += static_cast<char>(0xf0 | (c >> 18));
      text += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
      text += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
      text += static_cast<char>(0x80 | (c & 0x3f));
    }
  }
  return text;
}

Result<internal::CCompilerInfo> internal::parse_msvc_probe(std::string_view preprocessed) {
  while (!preprocessed.empty()) {
    std::string_view line = preprocessed.substr(0, preprocessed.find('\n'));
    preprocessed.remove_prefix(std::min(line.size() + 1, preprocessed.size()));
    std::vector<std::string_view> words;
    while (!line.empty()) {
      const std::size_t begin = line.find_first_not_of(" \t\r");
      if (begin == std::string_view::npos) {
        break;
      }
      line.remove_prefix(begin);
      words.push_back(line.substr(0, line.find_first_of(" \t\r")));
      line.remove_prefix(words.back().size());
    }
    const auto numbers = [&] {
      return std::all_of(words.begin() + 1, words.end(), [](std::string_view word) {
        return !word.empty() && word.find_first_not_of("0123456789") == std::string_view::npos;
      });
    };
    if (words.size() == 4 && words[0] == "mud_clang" && numbers()) {
      return CCompilerInfo{"Clang",
                           std::string(words[1]) + "." + std::string(words[2]) + "." +
                               std::string(words[3]),
                           "msvc"};
    }
    if (words.size() == 3 && words[0] == "mud_msvc" && numbers() && words[1].size() == 9) {
      // _MSC_FULL_VER 194435207 and _MSC_BUILD 1 are version 19.44.35207.1.
      const std::string_view full = words[1];
      const auto number = [](std::string_view digits) {
        return std::to_string(std::stoi(std::string(digits)));
      };
      return CCompilerInfo{"MSVC",
                           number(full.substr(0, 2)) + "." + number(full.substr(2, 2)) + "." +
                               number(full.substr(4)) + "." + number(words[2]),
                           "msvc"};
    }
  }
  return fail("it is neither MSVC nor clang-cl");
}


Result<internal::CCompilerInfo> internal::parse_c_compiler_macros(std::string_view macros) {
  return parse_identity(parse_defines(macros));
}

Result<Compiler> internal::parse_compiler_macros(std::string_view macros) {
  const std::map<std::string_view, std::string_view> defined = parse_defines(macros);
  auto info = parse_identity(defined);
  if (!info) {
    return std::unexpected(info.error());
  }
  Compiler compiler;
  compiler.id = std::move(info->id);
  compiler.version = std::move(info->version);
  compiler.frontend = std::move(info->frontend);
  if (defined.contains("_LIBCPP_VERSION")) {
    compiler.stdlib = "libc++";
  } else if (defined.contains("__GLIBCXX__")) {
    compiler.stdlib = "libstdc++";
  } else if (defined.contains("_MSVC_STL_VERSION")) {
    // Clang's own driver targeting MSVC uses Visual Studio's library.
    compiler.stdlib = "msvc";
  } else {
    return fail("its C++ standard library is neither libc++, libstdc++ nor MSVC's");
  }
  return compiler;
}

std::string developer_tools_help(std::string_view why) {
  if (const std::string folder = get_env("DEVELOPER_DIR").value_or(""); !folder.empty()) {
    return "DEVELOPER_DIR is set to " + folder + ": unset it, or set it to an installed Xcode";
  }
  if (why.find("license") != std::string_view::npos) {
    return "accept Xcode's license with `sudo xcodebuild -license`";
  }
  std::error_code error;
  if (why.find("developer path") != std::string_view::npos &&
      fs::exists("/Library/Developer/CommandLineTools/usr/bin/clang", error)) {
    return "the selected Xcode is gone; select the installed tools with `sudo xcode-select --reset`";
  }
  return internal::install_help(Os::macos, "");
}

std::string internal::install_help(Os os, std::string_view os_release) {
  if (os == Os::macos) {
    return "install one with `xcode-select --install`";
  }
  if (os == Os::windows) {
    return "install one with `winget install Microsoft.VisualStudio.2022.BuildTools --override "
           "\"--wait --passive --add Microsoft.VisualStudio.Workload.VCTools "
           "--includeRecommended\"`";
  }
  constexpr PackageNames packages = {"build-essential", "gcc-c++", "gcc-c++", "base-devel",
                                     "build-base"};
  const Distribution distribution = distribution_of(os_release);
  const std::string command = install_command(distribution, name_in(packages, distribution));
  return command.empty()
             ? "install a C++ compiler (GCC or Clang) with your distribution's package manager"
             : "install one with `" + command + "`";
}

namespace {

// The hashes of the two compiler files, which tell a wrapper script or another build of a
// compiler from the compiler it says it is (toolchain.md, "Build profile").
Result<Compiler> detect_posix_compiler(bool arguments) {
  auto cxx = locate({"C++", "CXX", "clang++", "c++"}, arguments);
  if (!cxx) {
    return std::unexpected(cxx.error());
  }
  auto cc = locate({"C", "CC", "clang", "cc"}, arguments);
  if (!cc) {
    return std::unexpected(cc.error());
  }
  fs::path sdk_path;
  fs::path sysroot;
  std::string sdk_version;
  if (internal::host_os() == Os::macos) {
    auto sdk = detect_macos_sdk();
    if (!sdk) {
      return std::unexpected(sdk.error());
    }
    sdk_path = std::move(sdk->path);
    sysroot = std::move(sdk->sysroot);
    sdk_version = std::move(sdk->version);
  }
  const auto environment = build_environment();
  auto compiler = identify_cxx(*cxx, sysroot, environment);
  if (!compiler) {
    return std::unexpected(compiler.error());
  }
  auto c_compiler = identify_c(*cc, sysroot, environment);
  if (!c_compiler) {
    return std::unexpected(c_compiler.error());
  }
  compiler->cxx = *cxx;
  compiler->cc = *cc;
  compiler->c_id = std::move(c_compiler->id);
  compiler->c_version = std::move(c_compiler->version);
  compiler->c_frontend = std::move(c_compiler->frontend);
  compiler->c_macros = std::move(c_compiler->macros);
  for (fs::path& folder : c_compiler->include_dirs) {
    if (std::find(compiler->include_dirs.begin(), compiler->include_dirs.end(), folder) ==
        compiler->include_dirs.end()) {
      compiler->include_dirs.push_back(std::move(folder));
    }
  }
  compiler->sdk_path = std::move(sdk_path);
  compiler->sysroot = std::move(sysroot);
  compiler->sdk_version = std::move(sdk_version);
  return compiler;
}

} // namespace

namespace {

// Where the links of `path` lead and, for a file, its size and time. Empty when it is not there.
std::string file_stamp(const fs::path& path) {
  std::error_code error;
  const fs::path real = fs::canonical(path, error);
  if (error) {
    return {};
  }
  std::string stamp = real.string();
  if (fs::is_regular_file(real, error)) {
    const auto size = fs::file_size(real, error);
    const auto time = fs::last_write_time(real, error).time_since_epoch();
    stamp += '\n' + std::to_string(size) + '\n' +
             std::to_string(std::chrono::duration_cast<std::chrono::nanoseconds>(time).count());
  }
  return stamp;
}

} // namespace

// The names that are looked up on PATH for the compilers of this machine, those of CC and CXX or
// the system's, each as "PATH:<name>" with what it leads to: another folder first on PATH
// (`scl enable`, a module, an activated environment) is another compiler.
constexpr std::string_view path_entry = "PATH:";

std::map<std::string, std::string> compilers_on_path() {
  std::map<std::string, std::string> found;
  for (const auto& [variable, fallback] : {std::pair{"CC", "cc"}, std::pair{"CXX", "c++"}}) {
    std::string name = get_env(variable).value_or("");
    if (name.empty() && internal::host_os() != Os::macos) {
      name = fallback;
    }
    if (!name.empty() && name.find('/') == std::string::npos) {
      found[std::string(path_entry) + name] = find_program(name).value_or(fs::path()).string();
    }
  }
  return found;
}

std::map<std::string, std::string> toolchain_files(const Compiler& compiler) {
  std::map<std::string, std::string> files;
  if (internal::host_os() == Os::windows) {
    return files;
  }
  std::vector<fs::path> paths = {compiler.cc, compiler.cxx};
  if (!compiler.sdk_path.empty()) {
    // The link that xcode-select moves is there only after somebody chose.
    paths.insert(paths.end(), {compiler.sdk_path, compiler.sysroot / "SDKSettings.json",
                               "/var/db/xcode_select_link"});
  }
  for (const fs::path& path : paths) {
    files[path.string()] = file_stamp(path);
  }
  files.merge(compilers_on_path());
  return files;
}

bool toolchain_unchanged(const std::map<std::string, std::string>& recorded) {
  return std::ranges::all_of(recorded, [](const auto& file) {
    if (file.first.starts_with(path_entry)) {
      const std::string name = file.first.substr(path_entry.size());
      return find_program(name).value_or(fs::path()).string() == file.second;
    }
    return file_stamp(file.first) == file.second;
  });
}

void internal::hash_compiler_files(Compiler& compiler) {
  auto home = home_dir();
  if (!home) {
    return;
  }
  const fs::path cache = *home / "toolchain" / "compilers.json";
  compiler.file_hash = compiler_file_hash(compiler.cxx, cache);
  compiler.c_file_hash = compiler_file_hash(compiler.cc, cache);
}

fs::path internal::archiver_tool(std::string_view name, Os os, const Compiler& compiler,
                                 const fs::path& installed_dir,
                                 const std::map<std::string, std::string>& environment) {
  std::vector<std::string> names;
  if (compiler.id == "Clang" && (name == "ranlib" || os != Os::macos)) {
    const std::string major = compiler.version.substr(0, compiler.version.find('.'));
    names.push_back("llvm-" + std::string(name) + "-" + major);
    names.push_back("llvm-" + std::string(name));
  }
  names.emplace_back(name);
  std::vector<fs::path> folders = {installed_dir};
  std::error_code error;
  if (const fs::path real = fs::canonical(compiler.cxx, error); !error) {
    folders.push_back(real.parent_path());
  }
  folders.push_back(compiler.cxx.parent_path());
  if (const auto path = environment.find("PATH"); path != environment.end()) {
    std::string_view list = path->second;
    while (!list.empty()) {
      const std::size_t end = std::min(list.find(':'), list.size());
      folders.emplace_back(list.substr(0, end));
      list.remove_prefix(std::min(end + 1, list.size()));
    }
  }
  for (const fs::path& folder : folders) {
    if (folder.empty() || !folder.is_absolute()) {
      continue;
    }
    for (const std::string& candidate : names) {
      const fs::path tool = folder / candidate;
      if (fs::is_regular_file(tool, error)) {
        return tool;
      }
    }
  }
  return {};
}

internal::VerboseInfo internal::parse_verbose(std::string_view printed) {
  VerboseInfo info;
  bool listing = false;
  while (!printed.empty()) {
    const std::size_t end = std::min(printed.find('\n'), printed.size());
    std::string_view line = printed.substr(0, end);
    printed.remove_prefix(std::min(end + 1, printed.size()));
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    if (line.starts_with("InstalledDir: ")) {
      info.installed_dir = line.substr(14);
    } else if (line == "#include <...> search starts here:") {
      listing = true;
    } else if (line == "End of search list.") {
      listing = false;
    } else if (listing && line.starts_with(' ')) {
      line.remove_prefix(1);
      constexpr std::string_view framework = " (framework directory)";
      if (line.ends_with(framework)) {
        line.remove_suffix(framework.size());
      }
      info.include_dirs.emplace_back(line);
    }
  }
  return info;
}

std::string internal::describe(const Compiler& compiler) {
  std::string text = "compiler: C++ " + compiler.id + " " + compiler.version + " (" +
                     compiler.stdlib + ", " + compiler.frontend + " front end) " +
                     compiler.cxx.string() + "; C " + compiler.c_id + " " + compiler.c_version +
                     " " + compiler.cc.string();
  if (!compiler.sdk_version.empty()) {
    text += "; SDK " + compiler.sdk_version;
  }
  return text;
}

std::optional<Compiler> compiler_in_environment(const std::string& environment_id) {
  if (internal::host_os() != Os::windows || environment_id.empty() ||
      environment_id.find_first_not_of("0123456789abcdef") != std::string::npos) {
    return std::nullopt;
  }
  const auto file = msvc_environment_file(environment_id);
  if (!file) {
    return std::nullopt;
  }
  auto environment = read_msvc_environment(*file);
  if (!environment) {
    return std::nullopt;
  }
  // Which processor it was set up for, it says itself.
  const auto target = environment->find("VSCMD_ARG_TGT_ARCH");
  auto cl = visual_studio_cl(Language{"C++", "CXX", "", ""}, *environment,
                             target == environment->end() ? msvc_host() : target->second);
  if (!cl) {
    return std::nullopt;
  }
  Compiler compiler;
  compiler.cc = *cl;
  compiler.cxx = std::move(*cl);
  compiler.stdlib = "msvc";
  compiler.environment = std::move(*environment);
  return compiler;
}

Result<Compiler> detect_compiler(bool arguments) {
  auto compiler = internal::host_os() == Os::windows ? detect_windows_compiler(arguments)
                                                     : detect_posix_compiler(arguments);
  if (compiler) {
    internal::hash_compiler_files(*compiler);
    detail(internal::describe(*compiler));
  }
  return compiler;
}

} // namespace mud
