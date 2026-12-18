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

#include "toolchain/internal.hpp"
#include "util/fs.hpp"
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

} // namespace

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

Result<Compiler> detect_compiler() {
  if (internal::host_os() == Os::windows) {
    return fail("compiler detection on Windows is not supported until milestone 2");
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
  compiler->sysroot = std::move(sysroot);
  compiler->sdk_version = std::move(sdk_version);
  return compiler;
}

} // namespace mud
