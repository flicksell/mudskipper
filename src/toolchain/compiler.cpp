// Compiler detection. See docs/contracts/toolchain.md, "Compiler detection".
#include <algorithm>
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
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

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

// What `xcrun <args>` prints on its first line. Nothing when xcrun is missing or fails, as it
// does on a Mac without the developer tools. Clears SDKROOT so a variable in the user's
// environment cannot redirect SDK lookups.
std::optional<std::string> xcrun(std::vector<std::string> args) {
  Command command;
  command.program = "xcrun";
  command.args = std::move(args);
  command.env["SDKROOT"] = "";
  auto printed = capture(command);
  if (!printed || printed->exit_code != 0) {
    return std::nullopt;
  }
  std::string line = first_line(printed->out);
  return line.empty() ? std::nullopt : std::optional<std::string>(std::move(line));
}

std::optional<fs::path> xcrun_path(std::vector<std::string> args) {
  auto line = xcrun(std::move(args));
  return line ? std::optional<fs::path>(std::move(*line)) : std::nullopt;
}

std::string host_install_help() {
  std::string os_release;
  if (internal::host_os() == Os::linux_os) {
    os_release = read_file("/etc/os-release").value_or("");
  }
  return internal::install_help(internal::host_os(), os_release);
}

struct Language {
  std::string_view name;       // for messages
  std::string_view variable;   // the environment variable that names the compiler
  std::string_view xcode_tool; // asked of xcrun on macOS
  std::string_view program;    // looked up on PATH on Linux
};

// The compiler for `language`: from the environment when set, else the system's.
Result<fs::path> locate(const Language& language) {
  if (auto value = get_env(language.variable); value && !value->empty()) {
    if (auto found = find_program(*value)) {
      // On macOS the programs in /usr/bin are small launchers for the selected toolchain. The
      // real compiler is what builds, and its folder is what the leak checks have to allow.
      if (internal::host_os() == Os::macos && found->parent_path() == "/usr/bin") {
        if (auto real = xcrun_path({"--find", found->filename().string()})) {
          return *real;
        }
      }
      return *found;
    }
    return fail("environment variable " + std::string(language.variable) + " is set to " + *value +
                    ", which is not an executable file",
                "set " + std::string(language.variable) + " to a " + std::string(language.name) +
                    " compiler, or unset it to use the system's");
  }
  const auto found = internal::host_os() == Os::macos
                         ? xcrun_path({"--find", std::string(language.xcode_tool)})
                         : find_program(language.program);
  if (!found) {
    return fail("no " + std::string(language.name) + " compiler found", host_install_help());
  }
  return *found;
}

struct MacosSdk {
  fs::path sysroot;
  std::string version;
};

// The macOS SDK path (symbolic links resolved) and version. A compiler without an SDK is
// reported as "no compiler found".
Result<MacosSdk> detect_macos_sdk() {
  auto raw_path = xcrun({"--show-sdk-path"});
  auto version = xcrun({"--show-sdk-version"});
  if (!raw_path || !version) {
    return fail("no compiler found: macOS SDK not found", host_install_help());
  }
  std::error_code error;
  fs::path resolved = fs::canonical(*raw_path, error);
  if (error || !fs::is_directory(resolved, error) || error) {
    return fail("no compiler found: macOS SDK not found", host_install_help());
  }
  return MacosSdk{std::move(resolved), std::move(*version)};
}

// Runs the C++ compiler in the clean build environment to learn what it is.
Result<Compiler> identify_cxx(const fs::path& cxx, const fs::path& sysroot) {
  Command probe;
  probe.program = cxx;
  // Every predefined macro, plus those of a standard library header: the library says which
  // one it is there. The source is the empty standard input.
  probe.args = {"-x", "c++", "-dM", "-E", "-include", "cstddef", "-"};
  // -include looks in the working directory first. The compiler's own folder is the one place
  // where a file of that name is no less trusted than the compiler.
  probe.cwd = cxx.parent_path();
  probe.base_env = build_environment();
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
    const std::string reason = first_line(printed->err);
    return fail(failure +
                (reason.empty() ? "exit code " + std::to_string(printed->exit_code) : reason));
  }
  auto compiler = internal::parse_compiler_macros(printed->out);
  if (!compiler) {
    return fail(failure + compiler.error().message);
  }
  compiler->macros = internal::macros_hash(printed->out);
  return compiler;
}

// Runs the C compiler in the clean build environment to learn what it is.
Result<internal::CCompilerInfo> identify_c(const fs::path& cc, const fs::path& sysroot) {
  Command probe;
  probe.program = cc;
  probe.args = {"-x", "c", "-dM", "-E", "-"};
  probe.cwd = cc.parent_path();
  probe.base_env = build_environment();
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
    const std::string reason = first_line(printed->err);
    return fail(failure +
                (reason.empty() ? "exit code " + std::to_string(printed->exit_code) : reason));
  }
  auto info = internal::parse_c_compiler_macros(printed->out);
  if (!info) {
    return fail(failure + info.error().message);
  }
  info->macros = internal::macros_hash(printed->out);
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

// The Visual Studio install with the C++ tools for this machine's architecture, from vswhere.
Result<internal::VisualStudio> find_visual_studio() {
  const auto program_files = get_env("ProgramFiles(x86)");
  const fs::path vswhere = fs::path(program_files.value_or("C:\\Program Files (x86)")) /
                           "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
  std::error_code ignored;
  if (!fs::is_regular_file(vswhere, ignored)) {
    return fail("no C++ compiler found: Visual Studio is not installed", host_install_help());
  }
  Command command;
  command.program = vswhere;
  command.args = {"-latest",   "-products", "*",       "-requires",
                  internal::host_arch() == Arch::arm64
                      ? "Microsoft.VisualStudio.Component.VC.Tools.ARM64"
                      : "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                  "-format",   "json",      "-utf8",   "-nologo"};
  auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  if (printed->exit_code != 0) {
    return fail("cannot ask vswhere for Visual Studio: " + first_line(printed->err));
  }
  auto found = internal::parse_vswhere(printed->out);
  if (!found) {
    return fail("no C++ compiler found: no Visual Studio install has the C++ tools",
                host_install_help());
  }
  return found;
}

std::string_view msvc_arch() { return internal::host_arch() == Arch::arm64 ? "arm64" : "x64"; }

// The folders of the base environment's PATH: the system's, then Windows PowerShell's.
std::string system_folders() {
  const std::string root = get_env("SystemRoot").value_or("C:\\Windows");
  return root + "\\System32;" + root + ";" + root + "\\System32\\Wbem";
}
std::string powershell_folder() {
  return get_env("SystemRoot").value_or("C:\\Windows") + "\\System32\\WindowsPowerShell\\v1.0\\";
}

// Runs vcvarsall.bat once and returns the environment it leaves behind.
Result<std::map<std::string, std::string>> capture_vcvars(const internal::VisualStudio& studio) {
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
                  "\"\"" + vcvarsall.string() + "\" " + std::string(msvc_arch()) +
                      " >nul && set\""};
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
    const std::string reason = first_line(printed->err);
    return fail("cannot set up the environment of Visual Studio in " + studio.path.string() +
                    ": vcvarsall.bat " +
                    (reason.empty() ? "exited with " + std::to_string(printed->exit_code)
                                    : "failed: " + reason),
                "repair the C++ workload with the Visual Studio Installer");
  }
  return environment;
}

// The environment of `studio`, from <home>/toolchain/msvc-<key>.json when an earlier run
// captured it, else captured now and saved there. A Visual Studio update changes the key.
Result<std::map<std::string, std::string>> msvc_environment(const internal::VisualStudio& studio) {
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  const std::string key = sha256_hex(studio.path.string() + '\n' + studio.version + '\n' +
                                     std::string(msvc_arch()))
                              .substr(0, 16);
  const fs::path cache = *home / "toolchain" / ("msvc-" + key + ".json");
  if (auto text = read_file(cache)) {
    const nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
    if (json.is_object()) {
      std::map<std::string, std::string> environment;
      for (const auto& [name, value] : json.items()) {
        if (value.is_string()) {
          environment[name] = value.get<std::string>();
        }
      }
      // A copy whose compiler is gone (Visual Studio repaired or moved) is captured again.
      const auto tools = environment.find("VCToolsInstallDir");
      std::error_code ignored;
      if (tools != environment.end() && fs::is_directory(tools->second, ignored)) {
        return environment;
      }
    }
  }
  auto environment = capture_vcvars(studio);
  if (!environment) {
    return std::unexpected(environment.error());
  }
  const nlohmann::json json(*environment);
  if (auto written = write_file(cache, json.dump(2, ' ', false,
                                                  nlohmann::json::error_handler_t::replace) +
                                           "\n");
      !written) {
    return std::unexpected(written.error());
  }
  return environment;
}

// Learns what an MSVC-style compiler (cl.exe or clang-cl) is by preprocessing a probe file.
Result<internal::CCompilerInfo> identify_msvc(const fs::path& compiler, bool cxx,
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
  auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  const std::string failure = "cannot identify the compiler " + compiler.string() + ": ";
  if (printed->exit_code != 0) {
    const std::string reason = first_line(printed->err + printed->out);
    return fail(failure +
                (reason.empty() ? "exit code " + std::to_string(printed->exit_code) : reason));
  }
  auto info = internal::parse_msvc_probe(printed->out);
  if (!info) {
    return fail(failure + info.error().message);
  }
  info->macros = internal::macros_hash(printed->out);
  return info;
}

// The C or C++ compiler on Windows: CC or CXX when set, else Visual Studio's cl.exe.
Result<fs::path> locate_msvc(const Language& language,
                             const std::map<std::string, std::string>& env) {
  if (auto value = get_env(language.variable); value && !value->empty()) {
    if (auto found = find_program(*value)) {
      return *found;
    }
    return fail("environment variable " + std::string(language.variable) + " is set to " + *value +
                    ", which is not an executable file",
                "set " + std::string(language.variable) + " to a " + std::string(language.name) +
                    " compiler, or unset it to use Visual Studio's");
  }
  const auto tools = env.find("VCToolsInstallDir");
  const std::string_view arch = msvc_arch();
  const fs::path cl = fs::path(tools == env.end() ? "" : tools->second) / "bin" /
                      ("Host" + std::string(arch)) / std::string(arch) / "cl.exe";
  std::error_code ignored;
  if (!fs::is_regular_file(cl, ignored)) {
    return fail("no " + std::string(language.name) + " compiler found: " + cl.string() +
                    " is missing",
                host_install_help());
  }
  return cl;
}

Result<Compiler> detect_windows_compiler() {
  auto studio = find_visual_studio();
  if (!studio) {
    return std::unexpected(studio.error());
  }
  auto environment = msvc_environment(*studio);
  if (!environment) {
    return std::unexpected(environment.error());
  }
  auto cxx = locate_msvc({"C++", "CXX", "", ""}, *environment);
  if (!cxx) {
    return std::unexpected(cxx.error());
  }
  auto cc = locate_msvc({"C", "CC", "", ""}, *environment);
  if (!cc) {
    return std::unexpected(cc.error());
  }
  auto cxx_info = identify_msvc(*cxx, true, *environment);
  if (!cxx_info) {
    return std::unexpected(cxx_info.error());
  }
  auto c_info = identify_msvc(*cc, false, *environment);
  if (!c_info) {
    return std::unexpected(c_info.error());
  }
  Compiler compiler;
  compiler.cc = *cc;
  compiler.cxx = *cxx;
  compiler.id = std::move(cxx_info->id);
  compiler.version = std::move(cxx_info->version);
  compiler.frontend = std::move(cxx_info->frontend);
  compiler.stdlib = "msvc";
  compiler.c_id = std::move(c_info->id);
  compiler.c_version = std::move(c_info->version);
  compiler.c_frontend = std::move(c_info->frontend);
  compiler.macros = std::move(cxx_info->macros);
  compiler.c_macros = std::move(c_info->macros);
  if (const auto sdk = environment->find("WindowsSDKVersion"); sdk != environment->end()) {
    std::string version = sdk->second;
    while (!version.empty() && (version.back() == '\\' || version.back() == '/')) {
      version.pop_back();
    }
    compiler.sdk_version = std::move(version);
  }
  compiler.environment = std::move(*environment);
  return compiler;
}

} // namespace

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

Result<internal::VisualStudio> internal::parse_vswhere(std::string_view json_text) {
  const nlohmann::json json = nlohmann::json::parse(json_text, nullptr, false);
  if (!json.is_array() || json.empty() || !json[0].is_object()) {
    return fail("vswhere reported no Visual Studio install");
  }
  const nlohmann::json& first = json[0];
  const auto path = first.find("installationPath");
  const auto version = first.find("installationVersion");
  if (path == first.end() || !path->is_string() || version == first.end() ||
      !version->is_string()) {
    return fail("vswhere reported no installation path");
  }
  return VisualStudio{fs::path(path->get<std::string>()), version->get<std::string>()};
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
  } else {
    return fail("its C++ standard library is neither libc++ nor libstdc++");
  }
  return compiler;
}

std::string internal::install_help(Os os, std::string_view os_release) {
  if (os == Os::macos) {
    return "xcode-select --install";
  }
  if (os == Os::windows) {
    return "winget install Microsoft.VisualStudio.2022.BuildTools with the C++ workload";
  }
  // ID names the distribution and ID_LIKE the ones it derives from, e.g.
  //   ID=linuxmint
  //   ID_LIKE="ubuntu debian"
  while (!os_release.empty()) {
    std::string_view line = os_release.substr(0, os_release.find('\n'));
    os_release.remove_prefix(std::min(line.size() + 1, os_release.size()));
    if (!line.starts_with("ID=") && !line.starts_with("ID_LIKE=")) {
      continue;
    }
    line.remove_prefix(line.find('=') + 1);
    while (!line.empty()) {
      const std::size_t begin = line.find_first_not_of(" \"'\r");
      if (begin == std::string_view::npos) {
        break;
      }
      line.remove_prefix(begin);
      const std::string_view word = line.substr(0, line.find_first_of(" \"'\r"));
      line.remove_prefix(word.size());
      if (word == "debian" || word == "ubuntu") {
        return "sudo apt install build-essential";
      }
      if (word == "fedora") {
        return "sudo dnf install gcc-c++";
      }
      if (word == "arch") {
        return "sudo pacman -S base-devel";
      }
    }
  }
  return "install a C++ compiler (GCC or Clang) with your distribution's package manager";
}

namespace {

// The hashes of the two compiler files, which tell a wrapper script or another build of a
// compiler from the compiler it says it is (toolchain.md, "Build profile").
void hash_compiler_files(Compiler& compiler) {
  auto home = home_dir();
  if (!home) {
    return;
  }
  const fs::path cache = *home / "toolchain" / "compilers.json";
  compiler.file_hash = internal::compiler_file_hash(compiler.cxx, cache);
  compiler.c_file_hash = internal::compiler_file_hash(compiler.cc, cache);
}

} // namespace

Result<Compiler> detect_compiler() {
  if (internal::host_os() == Os::windows) {
    auto compiler = detect_windows_compiler();
    if (compiler) {
      hash_compiler_files(*compiler);
    }
    return compiler;
  }
  auto cxx = locate({"C++", "CXX", "clang++", "c++"});
  if (!cxx) {
    return std::unexpected(cxx.error());
  }
  auto cc = locate({"C", "CC", "clang", "cc"});
  if (!cc) {
    return std::unexpected(cc.error());
  }
  fs::path sysroot;
  std::string sdk_version;
  if (internal::host_os() == Os::macos) {
    auto sdk = detect_macos_sdk();
    if (!sdk) {
      return std::unexpected(sdk.error());
    }
    sysroot = std::move(sdk->sysroot);
    sdk_version = std::move(sdk->version);
  }
  auto compiler = identify_cxx(*cxx, sysroot);
  if (!compiler) {
    return std::unexpected(compiler.error());
  }
  auto c_compiler = identify_c(*cc, sysroot);
  if (!c_compiler) {
    return std::unexpected(c_compiler.error());
  }
  compiler->cxx = *cxx;
  compiler->cc = *cc;
  compiler->c_id = std::move(c_compiler->id);
  compiler->c_version = std::move(c_compiler->version);
  compiler->c_frontend = std::move(c_compiler->frontend);
  compiler->c_macros = std::move(c_compiler->macros);
  compiler->sysroot = std::move(sysroot);
  compiler->sdk_version = std::move(sdk_version);
  hash_compiler_files(*compiler);
  return compiler;
}

} // namespace mud
