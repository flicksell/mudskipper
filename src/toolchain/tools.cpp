// Managed CMake and Ninja. See docs/contracts/toolchain.md, "Managed tools".
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <future>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "toolchain/internal.hpp"
#include "util/distribution.hpp"
#include "util/fetch.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

struct Asset {
  std::string_view file;       // the release asset's name
  std::string_view sha256;
  std::string_view executable; // inside the unpacked archive
};

struct Release {
  std::string_view tool;
  std::string_view version;
  std::string_view url; // of the release; an asset's file name is appended
  Asset macos;          // one universal archive
  Asset linux_x86_64;
  Asset linux_arm64;
  Asset windows_x86_64;
  Asset windows_arm64;
};

// The latest 4.5.x. Hashes are from cmake-4.5.1-SHA-256.txt, which Kitware publishes with the
// release.
constexpr Release cmake_release = {
    "cmake",
    "4.5.1",
    "https://github.com/Kitware/CMake/releases/download/v4.5.1/",
    {"cmake-4.5.1-macos-universal.tar.gz",
     "e1fb288543e4eb2a410e385ecebc64323bda51f0205782f2b094ccd5d572ca2d",
     "cmake-4.5.1-macos-universal/CMake.app/Contents/bin/cmake"},
    {"cmake-4.5.1-linux-x86_64.tar.gz",
     "83b71181fb62b4fe8f26067a9321448572e7a43bd04ff6c7f54a24c33698f16d",
     "cmake-4.5.1-linux-x86_64/bin/cmake"},
    {"cmake-4.5.1-linux-aarch64.tar.gz",
     "3bec208f11ed96c173032eeaf97937c54dd246acefee22acd7794a6b4e70d536",
     "cmake-4.5.1-linux-aarch64/bin/cmake"},
    {"cmake-4.5.1-windows-x86_64.zip",
     "bfe6eadb245dc8213e0d3feea316b520cb2aae92f5667ffd76059ba6b05c430c",
     "cmake-4.5.1-windows-x86_64/bin/cmake.exe"},
    {"cmake-4.5.1-windows-arm64.zip",
     "6782f11382941bb85c406eb3bd32a702222d8956535ae9cec5ee77395be2cc78",
     "cmake-4.5.1-windows-arm64/bin/cmake.exe"},
};

// The latest release. Ninja publishes no checksum file: each hash was computed from the
// downloaded asset and matches the digest GitHub's release API reports for it.
constexpr Release ninja_release = {
    "ninja",
    "1.13.2",
    "https://github.com/ninja-build/ninja/releases/download/v1.13.2/",
    {"ninja-mac.zip", "c99048673aa765960a99cf10c6ddb9f1fad506099ff0a0e137ad8960a88f321b",
     "ninja"},
    {"ninja-linux.zip", "5749cbc4e668273514150a80e387a957f933c6ed3f5f11e03fb30955e2bbead6",
     "ninja"},
    {"ninja-linux-aarch64.zip",
     "fd2cacc8050a7f12a16a2e48f9e06fca5c14fc4c2bee2babb67b58be17a607fc", "ninja"},
    {"ninja-win.zip", "07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65",
     "ninja.exe"},
    {"ninja-winarm64.zip", "e52f0bdef9dfb1003229dbd6508a508c4073fd017247002adc66e5e806cb0391",
     "ninja.exe"},
};

const Asset& asset_for(const Release& release, Os os, Arch arch) {
  switch (os) {
  case Os::linux_os:
    return arch == Arch::arm64 ? release.linux_arm64 : release.linux_x86_64;
  case Os::windows:
    return arch == Arch::arm64 ? release.windows_arm64 : release.windows_x86_64;
  case Os::macos:
    break;
  }
  return release.macos;
}

internal::ToolArchive archive_for(const Release& release, Os os, Arch arch) {
  const Asset& asset = asset_for(release, os, arch);
  return {std::string(release.tool), std::string(release.version),
          std::string(release.url).append(asset.file), std::string(asset.sha256),
          std::string(asset.executable)};
}

// A regular file this process may run. A tool unpacked without its executable bit is not one.
bool is_executable_file(const fs::path& path) {
  return find_program(path.string()).has_value(); // a path with a folder is checked, not searched
}

int process_id() {
#ifdef _WIN32
  return _getpid();
#else
  return getpid();
#endif
}

// What running `program` with --version ended with, when it did not end well; else empty.
std::string start_failure(const fs::path& program) {
  Command command;
  command.program = program;
  command.args = {"--version"};
  const auto printed = capture(command);
  if (!printed) {
    return printed.error().message;
  }
  if (printed->exit_code == 0) {
    return {};
  }
  const std::string said = printed->err.substr(0, printed->err.find('\n'));
  return said.empty() ? "exit code " + std::to_string(printed->exit_code) : said;
}

// In the folder of a tool: the programs beside the one that is run, with their sizes. The thousands
// of files of CMake's modules are left out, since the list is compared at every build.
constexpr std::string_view programs_file = ".mud-files";

Result<void> write_programs(const fs::path& folder, std::string_view executable) {
  auto files = file_list(folder);
  if (!files) {
    return std::unexpected(files.error());
  }
  const std::string_view beside = executable.substr(0, executable.rfind('/') + 1);
  std::string programs;
  for (std::string_view rest = *files; !rest.empty();) {
    const std::string_view line = rest.substr(0, rest.find('\n'));
    rest.remove_prefix(std::min(line.size() + 1, rest.size()));
    const std::string_view name = line.substr(line.find('\t') + 1);
    if (name.starts_with(beside) && name.find('/', beside.size()) == std::string_view::npos) {
      programs += std::string(line) + "\n";
    }
  }
  return write_file(folder / programs_file, programs);
}

// The program of the tool in `folder` that is gone or has another size than when it was unpacked,
// or empty. A tool that an older mud unpacked has no list.
std::string damaged_program(const fs::path& folder) {
  return damaged_file(folder, read_file(folder / programs_file).value_or(""));
}

// Downloads the archive into `staging`, checks it, unpacks it into `unpacked` and starts it once.
Result<void> fetch(const internal::ToolArchive& archive, const fs::path& staging,
                   const fs::path& unpacked) {
  // Under its own file name: the extension says how to unpack it.
  const fs::path file = staging / archive.url.substr(archive.url.find_last_of('/') + 1);
  if (auto downloaded = download(archive.url, file); !downloaded) {
    return std::unexpected(downloaded.error());
  }
  auto sha256 = sha256_file(file);
  if (!sha256) {
    return std::unexpected(sha256.error());
  }
  if (*sha256 != archive.sha256) {
    return fail("checksum mismatch for " + archive.url + ": expected " + archive.sha256 +
                    ", got " + *sha256,
                "the download is damaged or has been tampered with; try again");
  }
  progress("Unpacking " + archive.tool + " " + archive.version);
  auto extracted = extract(file, unpacked);
  progress({});
  if (!extracted) {
    return std::unexpected(extracted.error());
  }
  if (!is_executable_file(unpacked / archive.executable)) {
    if (fs::exists(unpacked / archive.executable) && lets_no_program_run(unpacked)) {
      return fail("no program may run on the disk of " + staging.parent_path().parent_path().string() +
                      ", which is mounted with `noexec`",
                  "set " + std::string(names::env_home) + " to a folder on another disk");
    }
    return fail(archive.url + " does not contain " + archive.executable + " as an executable file");
  }
  if (const std::string failure = start_failure(unpacked / archive.executable); !failure.empty()) {
    return fail("the " + archive.tool + " " + archive.version + " that " +
                    std::string(names::tool) + " downloads does not run on this machine: " + failure,
                "install CMake 3.28 or newer and Ninja, and set " + std::string(names::env_cmake) +
                    " and " + std::string(names::env_ninja) + " to them");
  }
  return write_programs(unpacked, archive.executable);
}

// The tool's executable under `tools_dir`, downloaded and unpacked first when it is not there.
Result<fs::path> install(const internal::ToolArchive& archive, const fs::path& tools_dir) {
  const std::string name = archive.tool + "-" + archive.version;
  const fs::path folder = tools_dir / name;
  const fs::path executable = (folder / archive.executable).make_preferred();
  // The folder only ever appears complete, by the rename below.
  const auto whole = [&] { return is_executable_file(executable) && damaged_program(folder).empty(); };
  if (whole()) {
    return executable;
  }

  // Two processes, also in containers that share the folder and give both the same id, unpack
  // the tool one after the other.
  auto lock = lock_file(tools_dir.parent_path() / "locks" / ("tool-" + name + ".lock"), [&] {
    status("Waiting", "for " + archive.tool + " " + archive.version +
                          ", which another mud process is downloading");
  });
  if (!lock) {
    return std::unexpected(lock.error());
  }
  if (whole()) {
    return executable;
  }
  if (const std::string file = damaged_program(folder); !file.empty()) {
    warning(archive.tool + " " + archive.version + " is damaged and is downloaded again: " + file +
            " is gone or was changed, in " + folder.string());
  }

  status("Downloading", archive.tool + " " + archive.version);
  // All work happens in a folder that belongs to this process, beside the final one so that
  // the rename cannot cross file systems. Being interrupted leaves only this folder behind, which
  // the next download removes.
  const std::string staging_prefix = name + ".tmp-";
  const fs::path staging = tools_dir / (staging_prefix + std::to_string(process_id()));
  const fs::path unpacked = staging / "unpacked";
  // The lock is ours: what is there was left by processes that were stopped. A folder without its
  // program was damaged since, and would be in the way.
  std::vector<fs::path> left = {folder};
  std::error_code error;
  for (fs::directory_iterator it(tools_dir, error), end; !error && it != end;
       it.increment(error)) {
    if (it->path().filename().string().starts_with(staging_prefix)) {
      left.push_back(it->path());
    }
  }
  for (const fs::path& path : left) {
    (void)remove_tree(path);
  }
  auto fetched = fetch(archive, staging, unpacked);
  std::error_code rename_error;
  if (fetched) {
    // Fails when an older mud, which takes no lock, installed the same tool in the meantime. Its
    // copy passed the same check, so it is used and ours is dropped.
    rename_path(unpacked, folder, rename_error);
  }
  (void)remove_tree(staging);
  if (!fetched) {
    return std::unexpected(fetched.error());
  }
  if (!is_executable_file(executable)) {
    return fail("cannot install " + name + " into " + folder.string() +
                    (rename_error ? ": " + os_message(rename_error) : ""),
                "delete " + folder.string() + " and try again");
  }
  return executable;
}

// The program that `value`, of MUD_CMAKE or MUD_NINJA, names. The program CMake's macOS app starts
// (`CMake.app/Contents/MacOS/CMake`) opens a window whatever its arguments are, so the command-line
// one of the app stands in for it; without that one there is none.
std::optional<fs::path> given_program(const std::string& value) {
  const auto found = find_program(value);
  if (!found) {
    return std::nullopt;
  }
  std::error_code error;
  const fs::path real = fs::weakly_canonical(*found, error); // a link to it is the same
  const fs::path contents = real.parent_path().parent_path();
  if (real.parent_path().filename() != "MacOS" || contents.filename() != "Contents" ||
      contents.parent_path().extension() != ".app") {
    return *found;
  }
  const fs::path command_line = contents / "bin" / "cmake";
  return is_executable_file(command_line) ? std::optional(command_line) : std::nullopt;
}

// Samurai, which some distributions install as `ninja`, writes no log that `ninja -t deps` could
// print, which the header check reads.
bool is_samurai(const fs::path& ninja) {
  std::error_code error;
  return fs::weakly_canonical(ninja, error).filename() == "samu";
}

// Where Alpine's `ninja-build` puts Ninja: samurai, which its `meson` needs, has the name `ninja`.
constexpr std::string_view alpine_ninja = "/usr/lib/ninja-build/bin/ninja";

// The system's own tool, for a system where the downloaded one cannot run: the one on the user's
// PATH.
Result<fs::path> system_tool(const std::string& tool) {
  const auto found = find_program(tool);
  const bool samurai = found && tool == "ninja" && is_samurai(*found);
  if (found && !samurai) {
    return *found;
  }
  if (const auto ninja = find_program(std::string(alpine_ninja)); ninja && tool == "ninja") {
    return *ninja;
  }
  const std::string_view title = tool == "cmake" ? "CMake" : "Ninja";
  const std::string why = samurai ? found->string() + " is samurai, which cannot take its place"
                                  : "there is no `" + tool + "` on PATH";
  const Distribution distribution = distribution_of(host_os_release());
  return fail("the " + std::string(title) + " that " + std::string(names::tool) +
                  " downloads needs glibc, which this system does not have, and " + why,
              distribution == Distribution::alpine
                  ? install_command(distribution, "cmake ninja-build")
                  : "install CMake 3.28 or newer and Ninja with your system's package manager");
}

// The executable named by `variable` when it is set, else the managed one, or the system's
// where that cannot run.
Result<fs::path> provide(std::string_view variable, const internal::ToolArchive& archive,
                         bool downloads_run) {
  if (auto value = get_env(variable); value && !value->empty()) {
    if (auto found = given_program(*value)) {
      return *found;
    }
    return fail("environment variable " + std::string(variable) + " is set to " + *value +
                    ", which is not an executable file",
                "point " + std::string(variable) + " at a " + archive.tool +
                    " executable, or unset it to let " + std::string(names::tool) +
                    " download " + archive.tool);
  }
  if (!downloads_run) {
    return system_tool(archive.tool);
  }
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  return install(archive, *home / "tools");
}

// "4.5.1" from the "cmake version 4.5.1" that `cmake --version` prints.
Result<std::string> read_cmake_version(const fs::path& cmake) {
  Command command;
  command.program = cmake;
  command.args = {"--version"};
  auto printed = capture(command);
  if (!printed) {
    return std::unexpected(printed.error());
  }
  constexpr std::string_view prefix = "cmake version ";
  const std::size_t found = printed->out.find(prefix);
  if (printed->exit_code == 0 && found != std::string::npos) {
    const std::size_t begin = found + prefix.size();
    std::string version =
        printed->out.substr(begin, printed->out.find_first_of(" \r\n", begin) - begin);
    if (!version.empty()) {
      return version;
    }
  }
  return fail("cannot read the version of " + cmake.string() +
              ": `--version` did not answer like CMake");
}

} // namespace

internal::ToolArchive internal::cmake_archive(Os os, Arch arch) {
  return archive_for(cmake_release, os, arch);
}

internal::ToolArchive internal::ninja_archive(Os os, Arch arch) {
  return archive_for(ninja_release, os, arch);
}

bool internal::downloads_run(Os os, Arch arch, const fs::path& root) {
  std::error_code error;
  return os != Os::linux_os ||
         fs::exists(root / (arch == Arch::arm64 ? "lib/ld-linux-aarch64.so.1"
                                                : "lib64/ld-linux-x86-64.so.2"),
                    error);
}

namespace {

// The folders of a PATH value, in order, empty entries left out: `;`-separated on Windows, where
// a folder may be quoted, and `:`-separated elsewhere.
std::vector<fs::path> path_folders(std::string_view path_list) {
#ifdef _WIN32
  constexpr char separator = ';';
#else
  constexpr char separator = ':';
#endif
  std::vector<fs::path> folders;
  std::size_t begin = 0;
  while (begin <= path_list.size()) {
    std::size_t end = path_list.find(separator, begin);
    if (end == std::string_view::npos) {
      end = path_list.size();
    }
    std::string_view folder = path_list.substr(begin, end - begin);
    if (separator == ';' && folder.size() >= 2 && folder.front() == '"' && folder.back() == '"') {
      folder = folder.substr(1, folder.size() - 2);
    }
    if (!folder.empty()) {
      folders.emplace_back(folder);
    }
    begin = end + 1;
  }
  return folders;
}

// Windows: whether `folder` is a WindowsApps folder. Without the Microsoft Store's Python, its
// python.exe and python3.exe only open the Store.
bool is_windows_apps(const fs::path& folder) {
  std::string name = folder.filename().string();
  if (name.empty()) {
    name = folder.parent_path().filename().string(); // a folder written with a final separator
  }
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return name == "windowsapps";
}

// Windows: the interpreter that the Python launcher `launcher` starts for `py -3`, or empty.
fs::path launcher_python(const fs::path& launcher) {
  Command command;
  command.program = launcher;
  // -X utf8: the path is printed in UTF-8, the narrow encoding of this process.
  command.args = {"-3", "-X", "utf8", "-c", "import sys; print(sys.executable)"};
  auto printed = capture(command);
  if (!printed || printed->exit_code != 0) {
    return {};
  }
  std::string_view line = printed->out;
  line = line.substr(0, line.find_first_of("\r\n"));
  const fs::path python(line);
  if (!python.is_absolute()) {
    return {};
  }
  return find_program(python.string()).value_or(fs::path());
}

} // namespace

fs::path internal::find_python(std::string_view path_list) {
  const std::vector<fs::path> folders = path_folders(path_list);
  if (host_os() != Os::windows) {
    for (const fs::path& folder : folders) {
      if (auto found = find_program((folder / "python3").string())) {
        return *found;
      }
    }
    return {};
  }
  for (const fs::path& folder : folders) {
    if (is_windows_apps(folder)) {
      continue;
    }
    for (const std::string_view name : {"python.exe", "python3.exe"}) {
      if (auto found = find_program((folder / name).string())) {
        return *found;
      }
    }
  }
  // A Python installed without being put on PATH, which is the installer's default: the
  // launcher it installs knows where.
  for (const fs::path& folder : folders) {
    if (auto launcher = find_program((folder / "py.exe").string())) {
      if (fs::path python = launcher_python(*launcher); !python.empty()) {
        return python;
      }
    }
  }
  return {};
}

Result<Tools> internal::ensure_tools_from(const ToolArchive& cmake, const ToolArchive& ninja,
                                          bool downloads_run) {
  // Ninja is there long before CMake is unpacked.
  auto getting_ninja =
      std::async(std::launch::async, [&] { return provide(names::env_ninja, ninja, downloads_run); });
  auto cmake_path = provide(names::env_cmake, cmake, downloads_run);
  auto ninja_path = getting_ninja.get();
  if (!cmake_path) {
    return std::unexpected(cmake_path.error());
  }
  if (!ninja_path) {
    return std::unexpected(ninja_path.error());
  }
  // The managed one is the archive's: its folder is only ever made whole from checked bytes.
  Result<std::string> version = cmake.version;
  if (const auto own = get_env(names::env_cmake); !downloads_run || (own && !own->empty())) {
    version = read_cmake_version(*cmake_path);
    if (!version) {
      return std::unexpected(version.error());
    }
  }
  return Tools{*cmake_path, *ninja_path, *version, chosen_python()};
}

Result<std::vector<ToolChoice>> tool_choices() {
  const Os os = internal::host_os();
  const Arch arch = internal::host_arch();
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  std::vector<ToolChoice> choices;
  for (const auto& [variable, archive] :
       {std::pair{names::env_cmake, internal::cmake_archive(os, arch)},
        std::pair{names::env_ninja, internal::ninja_archive(os, arch)}}) {
    ToolChoice choice;
    choice.tool = archive.tool;
    choice.variable = std::string(variable);
    choice.managed_version = archive.version;
    if (auto value = get_env(variable); value && !value->empty()) {
      choice.overridden = true;
      choice.value = *value;
      if (auto found = given_program(*value)) {
        choice.path = *found;
        choice.present = true;
      }
    } else if (!internal::downloads_run(os, arch)) {
      choice.from_system = true;
      if (auto found = system_tool(archive.tool)) {
        choice.path = *found;
        choice.present = true;
      } else {
        choice.missing = found.error();
      }
    } else {
      choice.path = (*home / "tools" / (archive.tool + "-" + archive.version) / archive.executable)
                        .make_preferred();
      choice.present = is_executable_file(choice.path);
    }
    choices.push_back(std::move(choice));
  }
  return choices;
}

// On Linux and macOS the system's python3, from the build environment's PATH. Windows has no system
// Python, and the build environment's PATH holds none: the user's PATH says which.
fs::path chosen_python() {
  return internal::find_python(internal::host_os() == Os::windows
                                   ? get_env("PATH").value_or("")
                                   : std::string(internal::build_path));
}

Result<Tools> ensure_tools() {
  const Os os = internal::host_os();
  const Arch arch = internal::host_arch();
  // Every build needs a compiler too: a machine without one is told so before the download.
  const auto choices = tool_choices();
  if (choices && std::ranges::any_of(*choices, [](const ToolChoice& choice) {
        return !choice.overridden && !choice.present;
      })) {
    if (auto compiler = detect_compiler(/*arguments=*/true); !compiler) {
      return std::unexpected(compiler.error());
    }
  }
  return internal::ensure_tools_from(internal::cmake_archive(os, arch),
                                     internal::ninja_archive(os, arch),
                                     internal::downloads_run(os, arch));
}

} // namespace mud
