// Argument parsing, command dispatch and all user-facing text. Rules: docs/contracts/cli.md.
#include "cli/cli.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "cli/adopt.hpp"
#include "cli/commands.hpp"
#include "deps/deps.hpp"
#include "driver/driver.hpp"
#include "driver/pure.hpp"
#include "driver/uses.hpp"
#include "driver/wrapped.hpp"
#include "index/index.hpp"
#include "inspect/inspect.hpp"
#include "intercept/intercept.hpp"
#include "manifest/manifest.hpp"
#include "manifest/workspace.hpp"
#include "model/package.hpp"
#include "util/fetch.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/result.hpp"
#include "util/suggest.hpp"
#include "util/update.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

const std::string tool(names::tool);
const std::string manifest_name(names::manifest);
const std::string lockfile_name(names::lockfile);

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

bool is_hex(std::string_view text, std::size_t length) {
  return text.size() == length && std::all_of(text.begin(), text.end(), [](char c) {
           return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
         });
}

std::string_view label_detail(std::string_view name, std::string_view label) {
  if (label.starts_with(name)) {
    if (label.size() == name.size()) {
      return {};
    }
    if (label[name.size()] == ' ') {
      return label.substr(name.size() + 1);
    }
  }
  return label;
}

void say_held(const Held& held) {
  status("Available", held.name + " " + held.beyond + ", which may break code written for " +
                          held.version + ": " +
                          ticked(std::string(names::tool) + " update " + held.name + "@" +
                                 held.beyond) +
                          " takes it");
}

std::unexpected<Error> usage_error(std::string message, std::string help = {}) {
  return fail(std::move(message), std::move(help), exit_usage);
}

// --- Arguments ----------------------------------------------------------------------------

constexpr std::string_view commands[] = {"new",    "init",   "build",  "run",
                                         "test",   "install", "compare", "clean", "add", "remove",
                                         "update", "status", "tree",   "search", "info",
                                         "doctor", "completions", "index", "help"};

struct Flag {
  std::string_view name;
  bool takes_value;
  // The commands it belongs to. Empty: every command, and accepted before the command too.
  std::vector<std::string_view> commands;
};

const std::vector<Flag>& flags() {
  static const std::vector<Flag> all = {
      {"-v", false, {}},
      {"--verbose", false, {}},
      {"-q", false, {}},
      {"--quiet", false, {}},
      {"-C", true, {}},
      {"--help", false, {}},
      {"--version", false, {}},
      {"--release", false, {"build", "run", "test", "compare"}},
      {"-j", true, {"build", "run", "test", "install", "compare"}},
      {"--jobs", true, {"build", "run", "test", "install", "compare"}},
      {"--pure", false, {"init", "build", "run", "test"}},
      {"--toolchain", true, {"build", "run", "test", "install"}},
      {"-p", true, {"build", "run", "test", "install", "add", "remove"}},
      {"--package", true, {"build", "run", "test", "install", "add", "remove"}},
      {"--prefix", true, {"install"}},
      {"--bin", true, {"run"}},
      {"--lib", false, {"new", "init"}},
      {"--name", true, {"init"}},
      {"--no-agents", false, {"new", "init"}},
      {"--isolated", false, {"init"}},
      {"-D", true, {"init"}},
      {"--all", false, {"help"}},
      {"--why", true, {"tree"}},
      {"--dev", false, {"add"}},
      {"--profile", true, {"add", "install"}},
      {"--system", true, {"add"}},
      {"--git", true, {"add"}},
      {"--tag", true, {"add"}},
      {"--branch", true, {"add"}},
      {"--rev", true, {"add"}},
      {"--url", true, {"add"}},
      {"--sha256", true, {"add"}},
      {"--path", true, {"add"}},
      {"--from-machine", false, {"add"}},
  };
  return all;
}

struct Args {
  std::string command; // empty: none given
  bool help = false;
  bool version = false;
  bool verbose = false;
  bool quiet = false;
  std::optional<std::string> dir; // -C
  bool release = false;
  std::optional<int> jobs;
  std::optional<std::string> toolchain;
  std::string prefix;
  std::vector<std::string> packages; // -p, as given
  std::string bin;
  bool lib = false;
  std::optional<std::string> name;
  bool no_agents = false;
  bool isolated = false;
  bool pure = false;
  std::map<std::string, std::string> cmake_options; // -D, by name, without a `:<type>`
  bool all = false; // help --all
  std::optional<std::string> why; // tree --why
  bool dev = false;
  Limits only; // --profile and --system
  std::optional<std::string> git;
  std::optional<std::string> tag;
  std::optional<std::string> branch;
  std::optional<std::string> rev;
  std::optional<std::string> url;
  std::optional<std::string> sha256;
  std::optional<std::string> path;
  bool from_machine = false;
  int ref_flags = 0;
  std::vector<std::string> positional;   // what follows the command and is not a flag
  std::vector<std::string> program_args; // `run`: what follows `--`
};

// The start of the help for a command there is not: the one that does what other tools call by this
// name, or one whose name is close.
std::string meant_command(std::string_view name) {
  constexpr std::pair<std::string_view, std::string_view> elsewhere[] = {
      {"list", "status"}, {"ls", "status"}, {"uninstall", "remove"},
      {"upgrade", "update"}, {"create", "new"}};
  for (const auto& [word, command] : elsewhere) {
    if (word == name) {
      return "did you mean " + ticked(command) + "? If not, ";
    }
  }
  return did_you_mean(name, commands);
}

// Puts the values of `--<noun>` in the order of `known`, each once; an error for one it lacks.
std::optional<Error> in_order(std::vector<std::string>& values,
                              std::span<const std::string_view> known, const std::string& noun) {
  std::string all;
  for (const std::string_view each : known) {
    all += (all.empty() ? "" : ", ") + std::string(each);
  }
  for (const std::string& value : values) {
    if (std::ranges::find(known, value) == known.end()) {
      return Error{"`--" + noun + "` names a " + noun + " that does not exist: " + ticked(value),
                   "the " + noun + "s are: " + all, exit_usage};
    }
  }
  std::vector<std::string> sorted;
  for (const std::string_view each : known) {
    if (std::ranges::find(values, each) != values.end()) {
      sorted.emplace_back(each);
    }
  }
  values = std::move(sorted);
  return std::nullopt;
}

Result<Args> parse(int argc, char** argv) {
  Args args;
  for (int i = 1; i < argc; ++i) {
    const std::string_view arg = argv[i];
    if (arg == "--" && args.command == "run") {
      args.program_args.assign(argv + i + 1, argv + argc);
      break;
    }
    if (arg.size() < 2 || arg[0] != '-' || arg == "--") {
      if (!args.command.empty()) {
        args.positional.emplace_back(arg);
      } else if (std::find(std::begin(commands), std::end(commands), arg) != std::end(commands)) {
        args.command = arg;
      } else {
        return usage_error("unknown command " + ticked(arg),
                           meant_command(arg) + "run " + ticked(tool + " help") +
                               " to see the commands");
      }
      continue;
    }

    // `--flag=value`, `-j4` and `-DNAME=value` carry their value with them.
    std::string_view name = arg;
    std::optional<std::string_view> attached;
    if (arg.starts_with("--")) {
      if (const std::size_t equals = arg.find('='); equals != std::string_view::npos) {
        name = arg.substr(0, equals);
        attached = arg.substr(equals + 1);
      }
    } else if ((arg.starts_with("-j") || arg.starts_with("-D")) && arg.size() > 2) {
      name = arg.substr(0, 2);
      attached = arg.substr(2);
    }

    const auto flag = std::find_if(flags().begin(), flags().end(),
                                   [&](const Flag& known) { return known.name == name; });
    if (flag == flags().end()) {
      std::vector<std::string_view> known;
      for (const Flag& one : flags()) {
        if (one.name.starts_with("--") && name.starts_with("--")) {
          known.push_back(one.name);
        }
      }
      return usage_error("unknown flag " + ticked(name),
                         did_you_mean(name, known) + "run " + ticked(tool + " help") +
                             " to see what is accepted");
    }
    if (!flag->commands.empty()) {
      if (args.command.empty()) {
        return usage_error(ticked(name) + " must come after the command",
                           "for example: " + tool + " " + std::string(flag->commands.front()) +
                               " " + std::string(name) + (flag->takes_value ? " <value>" : ""));
      }
      if (std::find(flag->commands.begin(), flag->commands.end(), args.command) ==
          flag->commands.end()) {
        return usage_error(ticked(name) + " cannot be used with " +
                               ticked(tool + " " + args.command),
                           (args.command == "install" && name == "--release"
                                ? "it installs the release build unless you say `--profile dev`; "
                                : std::string()) +
                               "run " + ticked(tool + " help " + args.command) +
                               " to see what it accepts");
      }
    }

    std::string value;
    if (!flag->takes_value) {
      if (attached) {
        return usage_error(ticked(name) + " takes no value");
      }
    } else {
      if (attached) {
        value = *attached;
      } else if (i + 1 < argc) {
        value = argv[++i];
      }
      if (value.empty()) {
        return usage_error(ticked(name) + " needs a value");
      }
    }

    if (name == "-v" || name == "--verbose") {
      args.verbose = true;
    } else if (name == "-q" || name == "--quiet") {
      args.quiet = true;
    } else if (name == "-C") {
      args.dir = value;
    } else if (name == "--help") {
      args.help = true;
    } else if (name == "--version") {
      args.version = true;
    } else if (name == "--release") {
      args.release = true;
    } else if (name == "-j" || name == "--jobs") {
      int jobs = 0;
      const char* const end = value.data() + value.size();
      const auto parsed = std::from_chars(value.data(), end, jobs);
      if (parsed.ec != std::errc() || parsed.ptr != end || jobs < 1) {
        return usage_error("invalid number of jobs " + ticked(value),
                           ticked(name) + " takes a whole number, 1 or more");
      }
      args.jobs = jobs;
    } else if (name == "--toolchain") {
      args.toolchain = value;
    } else if (name == "--prefix") {
      args.prefix = value;
    } else if (name == "-p" || name == "--package") {
      args.packages.push_back(value);
    } else if (name == "--bin") {
      args.bin = value;
    } else if (name == "--lib") {
      args.lib = true;
    } else if (name == "--name") {
      args.name = value;
    } else if (name == "--no-agents") {
      args.no_agents = true;
    } else if (name == "--pure") {
      args.pure = true;
    } else if (name == "--isolated") {
      args.isolated = true;
    } else if (name == "-D") {
      const std::size_t equals = value.find('=');
      const std::string option = value.substr(0, std::min(value.find(':'), equals));
      if (equals == std::string::npos || option.empty()) {
        return usage_error("`-D` takes `<name>=<value>`, and " + ticked(value) + " is not that",
                           "for example: " + tool + " init -DBUILD_DOCS=OFF");
      }
      args.cmake_options[option] = value.substr(equals + 1);
    } else if (name == "--all") {
      args.all = true;
    } else if (name == "--why") {
      args.why = value;
    } else if (name == "--dev") {
      args.dev = true;
    } else if (name == "--profile") {
      args.only.profiles.push_back(value);
    } else if (name == "--system") {
      args.only.systems.push_back(value);
    } else if (name == "--git") {
      args.git = value;
    } else if (name == "--tag") {
      args.tag = value;
      ++args.ref_flags;
    } else if (name == "--branch") {
      args.branch = value;
      ++args.ref_flags;
    } else if (name == "--rev") {
      args.rev = value;
      ++args.ref_flags;
    } else if (name == "--url") {
      args.url = value;
    } else if (name == "--sha256") {
      args.sha256 = value;
    } else if (name == "--path") {
      args.path = value;
    } else if (name == "--from-machine") {
      args.from_machine = true;
    }
  }

  if (args.command == "install" && args.only.profiles.size() > 1) {
    return usage_error("`--profile` can be given once: an install is of one profile");
  }
  if (auto unknown = in_order(args.only.profiles, names::profiles, "profile")) {
    return std::unexpected(std::move(*unknown));
  }
  if (auto unknown = in_order(args.only.systems, system_words, "system")) {
    return std::unexpected(std::move(*unknown));
  }
  // Every one is what the entry says without the key.
  if (args.only.profiles.size() == std::size(names::profiles)) {
    args.only.profiles.clear();
  }
  if (has_system(args.only, "windows") && has_system(args.only, "unix")) {
    args.only.systems.clear();
  }
  if (args.quiet && args.verbose) {
    return usage_error("`-q` and `-v` cannot be used together");
  }
  return args;
}

// --- Help ---------------------------------------------------------------------------------

std::string usage(std::string_view command) {
  const std::string build_flags = "      --release      Use the release profile\n"
                                  "  -j, --jobs <n>     Parallel build jobs, 1 or more\n"
                                  "      --toolchain <file>\n"
                                  "                     Build with this CMake toolchain file, for the\n"
                                  "                     system it names, in a folder of its own\n";
  const std::string pure_flag = "      --pure         Build from " + std::string(names::pure_manifest) +
                                ", which `" + tool + " init --pure`\n"
                                "                     writes, and not from the project's CMake files\n";
  const std::string members_flag =
      "  -p, --package <m>  In a workspace: the member <m>; may be repeated\n";
  const std::string member_flag = "  -p, --package <m>  In a workspace: the member <m>\n";
  if (command == "new") {
    return "Usage: " + tool + " new <name> [--lib] [--no-agents]\n\n"
           "Creates the folder <name> with " + manifest_name +
           ", a starter source file, .gitignore and AGENTS.md.\n\n"
           "Options:\n"
           "      --lib          Create a library with a test instead of an application\n"
           "      --no-agents    Do not write AGENTS.md\n";
  }
  if (command == "init") {
    return "Usage: " + tool +
           " init [--lib | --isolated] [-D <name>=<value>]... [--name <name>] [--no-agents]\n"
           "       " + tool + " init --pure\n\n"
           "Creates " + manifest_name +
           ", a starter source file, .gitignore and AGENTS.md in the current folder.\n"
           "In a folder with a CMakeLists.txt, writes no starter files: it configures the project\n"
           "once and lists in " + manifest_name + " what the project finds on this machine. Those come\n"
           "from the machine; everything else is isolated from it.\n"
           "Files that already exist are left alone.\n"
           "With --pure, writes what the project's CMake files build as " + std::string(names::pure_manifest) + ",\n"
           "and what that has no key for as " + std::string(names::pure_script) + ". It changes no other file.\n\n"
           "Options:\n"
           "      --lib          Create a library with a test instead of an application\n"
           "      --isolated     With a CMakeLists.txt: list nothing, so that nothing of this\n"
           "                     machine is used\n"
           "      --pure         With a CMakeLists.txt: a first version of a build without it\n"
           "  -D <name>=<value>  With a CMakeLists.txt: an option of the project's CMake, as cmake\n"
           "                     takes it, kept in " + manifest_name + "; may be repeated\n"
           "      --name <name>  The package name. Default: project() name or folder name\n"
           "      --no-agents    Do not write AGENTS.md\n";
  }
  if (command == "build") {
    return "Usage: " + tool + " build [-p <member>]... [--release] [-j <n>] [--toolchain <file>] [--pure]\n\n"
           "Builds every target of the project. A CMake project with no " + manifest_name + " is built as\n"
           "CMake builds it on this machine, and what it takes from the machine is said.\n"
           "In a workspace: every member at its root, and in a member's folder that member and\n"
           "what it needs.\n\n"
           "Options:\n" + build_flags + pure_flag + members_flag;
  }
  if (command == "run") {
    return "Usage: " + tool +
           " run [-p <member>] [--bin <name>] [--release] [-j <n>] [--toolchain <file>]\n"
           "           [--pure] [-- <args>...]\n\n"
           "Builds, then runs an executable in the current folder. What follows `--` is\n"
           "passed to the program, and " + tool + " exits with the program's exit code.\n\n"
           "Options:\n"
           "      --bin <name>   The executable to run, when the project has several\n" +
           build_flags + pure_flag + member_flag;
  }
  if (command == "compare") {
    return "Usage: " + tool + " compare [--release] [-j <n>]\n\n"
           "For a CMake project with a " + std::string(names::pure_manifest) + ", which `" + tool + " init --pure` writes: lists\n"
           "what differs between the build from that file and the one from the CMake files, a\n"
           "line for each. Compiles nothing of the project. Exits with 1 when they differ.\n\n"
           "Options:\n"
           "      --release      Compare the release builds\n"
           "  -j, --jobs <n>     Parallel build jobs for libraries, 1 or more\n";
  }
  if (command == "test") {
    return "Usage: " + tool + " test [<name>...] [-p <member>]... [--release] [-j <n>]\n"
           "           [--toolchain <file>] [--pure]\n\n"
           "Builds, then runs the tests: all of them, or only the ones named.\n"
           "In a workspace: every member's at its root, and in a member's folder its own.\n\n"
           "Options:\n" + build_flags + pure_flag + members_flag;
  }
  if (command == "install") {
    return "Usage: " + tool +
           " install --prefix <folder> [--profile <name>] [-p <member>]... [-j <n>]\n"
           "           [--toolchain <file>]\n\n"
           "Builds, then puts the project's programs, or its library with its headers and what\n"
           "CMake and pkg-config need to find it, into <folder>: bin, lib, include and share.\n"
           "Shared libraries that " + tool + " built for a program go along.\n"
           "With DESTDIR in the environment, everything is written below that folder.\n\n"
           "Options:\n"
           "      --prefix <folder>\n"
           "                     Where to; it is made when it is not there\n"
           "      --profile <name>\n"
           "                     The profile to install: release, unless you say dev\n"
           "  -j, --jobs <n>     Parallel build jobs, 1 or more\n"
           "      --toolchain <file>\n"
           "                     Build with this CMake toolchain file, for the\n"
           "                     system it names, in a folder of its own\n" + members_flag;
  }
  if (command == "clean") {
    return "Usage: " + tool + " clean\n\n"
           "Deletes " + std::string(names::project_dir) +
           "/ and compile_commands.json from the project, or from the workspace it is in.\n";
  }
  if (command == "add") {
    return "Usage: " + tool + " add <name>[@<version>]... [--dev] [--profile <name>] [--system <name>]\n"
           "       " + tool +
           " add <name> --git <url> [--tag <tag> | --branch <branch> | --rev <commit>] [--dev]\n"
           "       " + tool + " add <name> --url <url> [--sha256 <hash>] [--dev]\n"
           "       " + tool + " add <name> --path <folder> [--dev]\n"
           "       " + tool + " add <name>... --from-machine [--dev]\n\n"
           "Adds dependencies to " + manifest_name + " and pins them in " + lockfile_name + ".\n"
           "A name alone is a library of the index, at its newest version. Of several names\n"
           "all are added, or none when one cannot be; those that are there already stay as they are.\n"
           "Fetches and builds nothing. In a CMake project with no " + manifest_name + ", writes one that\n"
           "leaves everything else to this machine.\n\n"
           "Options:\n"
           "      --dev              Add to [dev-dependencies]\n"
           "      --profile <name>   Only in builds of this profile: dev, or release\n"
           "      --system <name>    Only on this system: windows, macos, linux, or unix for all but\n"
           "                         Windows. May be given more than once\n"
           "      --git <url>        Git repository source\n"
           "      --tag <tag>        Git tag to resolve (with --git)\n"
           "      --branch <branch>  Git branch to resolve (with --git)\n"
           "      --rev <commit>     Full 40-character git commit (with --git)\n"
           "      --url <url>        Archive source\n"
           "      --sha256 <hash>    Archive SHA-256 hash (with --url; computed if omitted)\n"
           "      --path <folder>    A folder on disk, relative to the current folder\n"
           "      --from-machine     Installed on this machine, and not built. The exception: the\n"
           "                         build then depends on what this machine has\n"
           "  -p, --package <m>      In a workspace: the member <m> gets them\n";
  }
  if (command == "remove") {
    return "Usage: " + tool + " remove <name>... [-p <member>]\n\n"
           "Removes dependencies from " + manifest_name + " and " + lockfile_name + ".\n\n"
           "Options:\n" + member_flag;
  }
  if (command == "update") {
    return "Usage: " + tool + " update [<name>[@<version>]...]\n\n"
           "Resolves dependencies again and rewrites " + lockfile_name + ".\n"
           "Without names, updates every dependency and drops unused lockfile entries. A library\n"
           "of the index gets the newest version before a release that may break code written for\n"
           "the one it has, or the one named after `@`.\n";
  }
  if (command == "index") {
    return "Usage: " + tool + " index update\n\n"
           "Fetches the library index now from where " + std::string(names::env_index) +
           " says, by default\n" + std::string(names::default_index) + ".\n";
  }
  if (command == "status") {
    return "Usage: " + tool + " status\n\n"
           "Lists every dependency of the project and where it comes from: the store, a\n"
           "FetchContent declaration, vendored code, or this machine, and for one from this\n"
           "machine what moving it to " + tool + " takes. Reads the last build's configure.\n";
  }
  if (command == "tree") {
    return "Usage: " + tool + " tree [--why <name>]\n\n"
           "Shows the project's dependencies as a tree, as the last build resolved them.\n"
           "Builds nothing: before the first build only the direct dependencies are known.\n\n"
           "Options:\n"
           "      --why <name>   Show every path from the project to that package\n";
  }
  if (command == "completions") {
    return "Usage: " + tool + " completions <shell>\n\n"
           "Prints a script that completes " + tool +
           "'s commands, flags and help topics in <shell>:\n"
           "bash, zsh, fish or powershell. To load it:\n\n"
           "  bash        eval \"$(" + tool + " completions bash)\"\n"
           "  zsh         source <(" + tool + " completions zsh)\n"
           "  fish        " + tool + " completions fish | source\n"
           "  powershell  " + tool + " completions powershell | Out-String | Invoke-Expression\n";
  }
  if (command == "doctor") {
    return "Usage: " + tool + " doctor\n\n"
           "Checks what building needs on this machine: the compiler, CMake and Ninja, git,\n"
           "the per-user folder, the index and the network. One line each, with what to do\n"
           "when a check is not `ok`. Exits with 1 when building is not possible.\n";
  }
  if (command == "search") {
    return "Usage: " + tool + " search [<word>...]\n\n"
           "Lists the libraries of the index that have every <word> in their name, description,\n"
           "CMake package names or repository, case ignored; every library without one. One\n"
           "line each: name, version, how it is built, and what it is.\n";
  }
  if (command == "info") {
    return "Usage: " + tool + " info <name>[@<version>]\n\n"
           "Shows a library of the index: where the index comes from, its source, the CMake\n"
           "package names that mean it, the targets it links and its settings; and, in a\n"
           "project, its table in " + manifest_name + " and what " + lockfile_name +
           " pins for it.\n";
  }
  if (command == "help") {
    return "Usage: " + tool + " help [<command> | <topic>]\n"
           "       " + tool + " help --all\n\n"
           "Shows how to use " + tool + ", one of its commands, or a page of its reference.\n"
           "The topics:\n\n" + cli::help_topic_list() + "\n"
           "Options:\n"
           "      --all          Print every topic's page\n";
  }
  return tool + " " + MUD_VERSION + ": builds C and C++ projects\n\n"
         "Usage: " + tool + " [-C <dir>] [-v | -q] <command> [<arguments>]\n\n"
         "Commands:\n"
         "  new <name>          Create a project in a new folder\n"
         "  init                Create a project in the current folder\n"
         "  build               Build every target\n"
         "  run                 Build, then run an executable\n"
         "  test                Build, then run the tests\n"
         "  install             Build, then put the result into a folder or a system\n"
         "  compare             Say how a build without CMake files would differ\n"
         "  clean               Delete what " + tool + " generated\n"
         "  add <name>...       Add dependencies to " + manifest_name + " and " + lockfile_name + "\n"
         "  remove <name>...    Remove dependencies from " + manifest_name + " and " + lockfile_name + "\n"
         "  update [<name>...]  Resolve dependencies again and rewrite " + lockfile_name + "\n"
         "  status              List the dependencies and where each comes from\n"
         "  tree                Show the dependency graph of the last build\n"
         "  search [<word>...]  Look for a library in the index\n"
         "  info <name>         Show a library of the index, and what the project pins\n"
         "  doctor              Check what building needs on this machine\n"
         "  completions <shell> Print a completion script for bash, zsh, fish or powershell\n"
         "  index update        Fetch the newest library index\n"
         "  help [<command>]    Show this text, how to use one command, or a topic below\n\n"
         "Options:\n"
         "  -C <dir>            Act as if started in <dir>\n"
         "  -v, --verbose       Show the commands " + tool + " runs and full compiler command lines\n"
         "  -q, --quiet         Print nothing but errors and the program's own output\n"
         "      --help          Show this text\n"
         "      --version       Print the version\n\n"
         "Environment:\n"
         "  " + std::string(names::env_home) +
         "                 Location of the per-user folder\n"
         "  " + std::string(names::env_cmake) + ", " + std::string(names::env_ninja) +
         "     Use these executables instead of the managed ones\n"
         "  " + std::string(names::env_registry) +
         "             Folder of index files to use instead of the index\n"
         "  " + std::string(names::env_index) +
         "                Where the index is fetched from, or `" + std::string(names::builtin_index) +
         "`\n"
         "  " + std::string(names::env_no_package_commands) +
         "  Refuse `commands` recipes that come from libraries' own files\n"
         "  CC, CXX                  Choose the compiler\n"
         "  NO_COLOR                 Disable colour\n"
         "  " + std::string(names::env_no_agents) +
         "            Do not write AGENTS.md in new projects\n\n"
         "Help topics (" + tool + " help <topic>, or " + tool + " help --all for every one):\n" +
         cli::help_topic_list();
}

int show(const std::string& text) {
  print(text);
  return 0;
}

// --- new and init ---------------------------------------------------------------------------

const std::string name_rule = "a name starts with a lower-case letter, continues with lower-case "
                              "letters, digits, `_` or `-`, and has at most 64 characters";

// The package-name pattern of docs/contracts/manifest.md: ^[a-z][a-z0-9_-]{0,63}$
bool valid_package_name(std::string_view name) {
  const auto lower = [](char c) { return c >= 'a' && c <= 'z'; };
  return !name.empty() && name.size() <= 64 && lower(name[0]) &&
         std::all_of(name.begin(), name.end(), [&](char c) {
           return lower(c) || (c >= '0' && c <= '9') || c == '_' || c == '-';
         });
}

std::string namespace_of(std::string_view name) {
  std::string ns(name);
  std::replace(ns.begin(), ns.end(), '-', '_');
  return ns;
}

bool is_cpp_keyword(std::string_view word) {
  // C++ keywords and alternative operator tokens ([lex.key]), sorted in ASCII order.
  static constexpr std::string_view keywords[] = {
      "alignas",  "alignof",          "and",           "and_eq",       "asm",         "auto",
      "bitand",   "bitor",            "bool",          "break",        "case",        "catch",
      "char",     "char16_t",         "char32_t",      "char8_t",      "class",       "co_await",
      "co_return", "co_yield",        "compl",         "concept",      "const",       "const_cast",
      "consteval", "constexpr",       "constinit",     "continue",     "decltype",    "default",
      "delete",   "do",               "double",        "dynamic_cast", "else",        "enum",
      "explicit", "export",           "extern",        "false",        "float",       "for",
      "friend",   "goto",             "if",            "inline",       "int",         "long",
      "mutable",  "namespace",        "new",           "noexcept",     "not",         "not_eq",
      "nullptr",  "operator",         "or",            "or_eq",        "private",     "protected",
      "public",   "register",         "reinterpret_cast", "requires",  "return",      "short",
      "signed",   "sizeof",           "static",        "static_assert", "static_cast", "struct",
      "switch",   "template",         "this",          "thread_local", "throw",       "true",
      "try",      "typedef",          "typeid",        "typename",     "union",       "unsigned",
      "using",    "virtual",          "void",          "volatile",     "wchar_t",     "while",
      "xor",      "xor_eq",
  };
  static_assert(std::is_sorted(std::begin(keywords), std::end(keywords)));
  return std::binary_search(std::begin(keywords), std::end(keywords), word);
}

Result<void> check_library_name(std::string_view name, bool for_init) {
  const std::string ns = namespace_of(name);
  std::string reason;
  if (is_cpp_keyword(ns)) {
    reason = ns == name ? "it is a C++ keyword" : "namespace " + ticked(ns) + " is a C++ keyword";
  } else if (is_reserved_library_name(name)) {
    reason = "CMake has a target of that name in every build";
  } else {
    return {};
  }
  return usage_error("cannot use " + ticked(name) + " for a library: " + reason,
                     for_init ? "choose another name with `--name <name>`"
                              : "choose another name");
}

bool present(const fs::path& path) {
  std::error_code ignored;
  return fs::exists(fs::symlink_status(path, ignored)); // a dangling link exists too
}

// `text` made into a package name: lower-cased, with each run of characters a package name may
// not contain (and of `-`) made one `-`, and none at either end. Empty when that is not a valid
// package name.
std::string derived_package_name(std::string_view text) {
  std::string name;
  bool separator = false;
  for (const char c : text) {
    const char l = (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
    if ((l >= 'a' && l <= 'z') || (l >= '0' && l <= '9') || l == '_') {
      if (separator && !name.empty()) {
        name += '-';
      }
      separator = false;
      name += l;
    } else {
      separator = true;
    }
  }
  return valid_package_name(name) ? name : std::string();
}

// The package name of a wrapped manifest, and the name it was made from when it differs.
struct WrappedName {
  std::string name;
  std::string from; // empty when `name` was taken as it is
};

// Picks the package name for a wrapped CMake project in `folder`, where it is only a label:
// `--name` when given, else the first project() call in CMakeLists.txt when it is a valid
// package name, else the folder name when it is one, else the first of the two that can be made
// into one. Else the folder name, which is not valid.
WrappedName wrapped_init_name(const fs::path& folder,
                              const std::optional<std::string>& explicit_name) {
  if (explicit_name) {
    return {*explicit_name, ""};
  }
  std::vector<std::string> candidates;
  if (const auto text = read_file(folder / "CMakeLists.txt")) {
    if (const wrapped::Scan scanned = wrapped::scan(*text); scanned.project_name) {
      candidates.push_back(*scanned.project_name);
    }
  }
  candidates.push_back(folder.filename().string());
  for (const std::string& candidate : candidates) {
    if (valid_package_name(candidate)) {
      return {candidate, ""};
    }
  }
  for (const std::string& candidate : candidates) {
    if (std::string derived = derived_package_name(candidate); !derived.empty()) {
      return {std::move(derived), candidate};
    }
  }
  return {candidates.back(), ""};
}

// The subject of the `Creating` line of a wrapped manifest.
std::string wrapped_manifest_label(const WrappedName& name) {
  std::string label = manifest_name + " for " + ticked(name.name);
  if (!name.from.empty()) {
    label += " (named after " + ticked(name.from) + ")";
  }
  return label;
}

// No `cpp`: the project keeps the C++ standard its own CMake chooses (wrapped.md). `options` are
// the project's own, as `-D` gave them.
std::string wrapped_manifest_text(std::string_view name,
                                  const std::map<std::string, std::string>& options = {}) {
  std::string text = "[package]\nname = \"" + std::string(name) +
                     "\"\nversion = \"0.1.0\"\n\n[cmake]\nroot = \"CMakeLists.txt\"\n";
  std::string list;
  for (const auto& [option, value] : options) {
    const bool bare = option.find('.') == std::string::npos;
    list += (list.empty() ? "" : ", ") + (bare ? option : adopt::toml_string(option)) + " = " +
            (value == "ON" ? "true" : value == "OFF" ? "false" : adopt::toml_string(value));
  }
  return list.empty() ? text : text + "options = { " + list + " }\n";
}

// "3 tests", "1 test"; empty for none.
std::string counted(std::size_t count, const std::string& what) {
  if (count == 0) return {};
  const bool y = what.ends_with('y');
  return std::to_string(count) + " " + (count == 1 ? what : y ? what.substr(0, what.size() - 1) + "ies" : what + "s");
}

// `mud init --pure` (pure.md).
Result<int> init_pure(const fs::path& folder) {
  const WrappedName name = wrapped_init_name(folder, std::nullopt);
  const auto files = draft_pure(folder, name.name);
  if (!files) {
    return std::unexpected(files.error());
  }
  std::string parts = files->library ? "a library" : "";
  for (const std::string& part : {counted(files->programs, "program"), counted(files->tests, "test"),
                                  counted(files->dependencies, "more dependency")}) {
    parts += part.empty() ? "" : (parts.empty() ? "" : ", ") + part;
  }
  status("Creating", std::string(names::pure_manifest) + ": " + parts);
  if (!files->script.empty()) {
    status("Creating", std::string(names::pure_script) + ": what " + std::string(names::pure_manifest) +
                           " has no key for");
  }
  // What would stop the build from it: a first version may need a hand.
  if (const auto package = load_pure_package(folder); !package) {
    warning(package.error().message + (package.error().help.empty() ? "" : ": " + package.error().help));
  }
  status("Note", "your CMake files still build as before; " + ticked(tool + " compare") +
                     " says what is different");
  return 0;
}

// `mud compare` (pure.md).
Result<int> compare_command(const fs::path& root, ProfileName profile, std::optional<int> jobs) {
  const auto result = compare_pure(root, profile, jobs);
  if (!result) {
    return std::unexpected(result.error());
  }
  const std::string where = "in the " + std::string(to_string(profile)) + " build on " + std::string(target_system());
  if (result->differences.empty()) {
    std::string parts;
    for (const std::string& part : {counted(result->programs, "program"), counted(result->sources, "source file"),
                                    counted(result->tests, "test")}) {
      parts += part.empty() ? "" : (parts.empty() ? ": " : ", ") + part;
    }
    print("No difference " + where + parts + "\n");
    return 0;
  }
  std::string text;
  for (const std::string& line : result->differences) {
    text += line + "\n";
  }
  print(text + counted(result->differences.size(), "difference") + " " + where + "\n");
  return 1;
}

// What to do when one of `names` is no library of the index but a member of a workspace above
// `project`, which the project itself is not in; else empty.
std::string member_outside(const fs::path& project, const std::vector<std::string>& names) {
  for (fs::path folder = project.parent_path(); folder.has_relative_path(); folder = folder.parent_path()) {
    if (!present(folder / manifest_name)) {
      continue;
    }
    const auto workspace = load_workspace(folder);
    if (!workspace) {
      return {};
    }
    for (const std::string& name : names) {
      if (workspace->find(name) != nullptr) {
        return ticked(name) + " is a member of the workspace in " + folder.string() +
               ", and this project is not: add " +
               ticked(project.lexically_relative(folder).generic_string()) + " to `members` in " +
               (folder / manifest_name).string();
      }
    }
    return {};
  }
  return {};
}

// The first line of `new` and `init`. A mud.toml that is there already is kept as it is.
void say_creating(const fs::path& folder, const std::string& what) {
  if (present(folder / manifest_name)) {
    status("Keeping", manifest_name + ", which is there already");
  } else {
    status("Creating", what);
  }
}

// Writes the wrapped manifest `manifest` (and .gitignore and AGENTS.md if absent) into
// `folder`, with no starter source files. Files that are already there are left alone.
Result<int> create_wrapped(const fs::path& folder, const WrappedName& name,
                           const std::string& manifest, bool agents) {
  std::vector<std::pair<std::string, std::string>> files = {
      {manifest_name, manifest},
      {".gitignore", std::string(names::project_dir) + "/\ncompile_commands.json\n"},
  };
  if (agents) {
    files.emplace_back("AGENTS.md", cli::agents_text(name.name, true));
  }
  say_creating(folder, wrapped_manifest_label(name));
  for (const auto& [path, content] : files) {
    if (present(folder / path)) {
      continue;
    }
    // `src` or `include` may already be there: a link would take the file out of the folder.
    if (auto checked = check_no_links(folder, path, PathKind::file); !checked) {
      return std::unexpected(checked.error());
    }
    if (auto written = write_file(folder / path, content); !written) {
      return std::unexpected(written.error());
    }
  }
  return 0;
}

// Writes the starter project into `folder`. A file that is already there is left alone.
Result<int> create(const fs::path& folder, const std::string& name, bool lib, bool agents) {
  const std::string ns = namespace_of(name);
  const std::string header = name + "/" + name + ".hpp";

  std::vector<std::pair<std::string, std::string>> files;
  files.emplace_back(manifest_name,
                     "[package]\nname = \"" + name + "\"\nversion = \"0.1.0\"\ncpp = 20\n");
  if (lib) {
    files.emplace_back("include/" + header, "#pragma once\n\n"
                                            "namespace " + ns + " {\n\n"
                                            "int add(int a, int b);\n\n"
                                            "} // namespace " + ns + "\n");
    files.emplace_back("src/" + name + ".cpp", "#include \"" + header + "\"\n\n"
                                               "namespace " + ns + " {\n\n"
                                               "int add(int a, int b) { return a + b; }\n\n"
                                               "} // namespace " + ns + "\n");
    // Named after the package: the members of a workspace may not have two tests of one name.
    files.emplace_back("tests/" + name + ".cpp", "#include \"" + header + "\"\n\n"
                                        "int main() { return " + ns +
                                            "::add(2, 3) == 5 ? 0 : 1; }\n");
  } else {
    files.emplace_back("src/main.cpp", "#include <iostream>\n\n"
                                       "int main() {\n"
                                       "  std::cout << \"Hello from " + name + "!\\n\";\n"
                                       "  return 0;\n"
                                       "}\n");
  }
  files.emplace_back(".gitignore", std::string(names::project_dir) + "/\ncompile_commands.json\n");
  if (agents) {
    files.emplace_back("AGENTS.md", cli::agents_text(name, false));
  }

  say_creating(folder, (lib ? "library " : "application ") + ticked(name));
  for (const auto& [path, content] : files) {
    if (present(folder / path)) {
      continue;
    }
    // `src` or `include` may already be there: a link would take the file out of the folder.
    if (auto checked = check_no_links(folder, path, PathKind::file); !checked) {
      return std::unexpected(checked.error());
    }
    if (auto written = write_file(folder / path, content); !written) {
      return std::unexpected(written.error());
    }
  }
  if (const auto workspace = workspace_without(folder)) {
    const std::string member = folder.lexically_relative(*workspace).generic_string();
    status("Note", ticked(name) + " is no member of the workspace above it yet: add \"" + member + "\" to `members` in " +
                       as_named(*workspace / manifest_name).string());
  }
  return 0;
}

// What `mud --version` prints: the version, the commit it was built from when known, and the
// target it was compiled for (one slice of a universal macOS binary names its own).
std::string version_text() {
#if defined(__x86_64__) || defined(_M_X64)
  const std::string arch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
  const std::string arch = "aarch64";
#else
  const std::string arch = "unknown";
#endif
#if defined(__APPLE__)
  const std::string system = "apple-darwin";
#elif defined(_WIN32)
  const std::string system = "pc-windows-msvc";
#elif defined(__linux__) && defined(__GLIBC__)
  const std::string system = "unknown-linux-gnu";
#elif defined(__linux__)
  const std::string system = "unknown-linux-musl";
#else
  const std::string system = "unknown";
#endif
  const std::string commit = MUD_COMMIT;
  return tool + " " + MUD_VERSION + " (" + (commit.empty() ? "" : commit + " ") + arch + "-" +
         system + ")\n";
}

// The command table as completion scripts need it: every command, the flags that every command
// takes, and each command's own flags and fixed arguments.
cli::CompletionTable completion_table() {
  cli::CompletionTable table;
  table.commands.assign(std::begin(commands), std::end(commands));
  for (const Flag& flag : flags()) {
    if (flag.commands.empty()) {
      table.global_flags.push_back(flag.name);
    }
    for (const std::string_view command : flag.commands) {
      table.words[command].push_back(flag.name);
    }
  }
  std::vector<std::string_view>& help = table.words["help"];
  help.insert(help.end(), std::begin(commands), std::end(commands));
  for (const cli::HelpTopic& topic : cli::help_topics()) {
    help.push_back(topic.name);
  }
  const std::vector<std::string_view>& shells = cli::completion_shells();
  table.words["completions"].assign(shells.begin(), shells.end());
  table.words["index"].push_back("update");
  return table;
}

// The workspace a command runs in, and the members it is about.
struct Scope {
  std::optional<Workspace> workspace; // none: a project of one package
  std::vector<std::string> members;   // selected with -p, or by the folder; empty: all of them
};

// Finds the workspace of the project in `root`, which then becomes the workspace's root
// (docs/contracts/workspace.md, "Commands").
Result<Scope> find_scope(fs::path& root, const std::string& command, const Args& args) {
  Scope scope;
  auto found = workspace_root(root);
  if (!found) {
    return std::unexpected(found.error());
  }
  if (!*found) {
    if (!args.packages.empty()) {
      return usage_error("`-p` selects a member of a workspace, and " + ticked(root.string()) +
                             " is in none",
                         "a workspace is a folder whose " + manifest_name + " has [workspace], with "
                         "this one among its `members`");
    }
    return scope;
  }
  // An entry that does not go with another member's has to be one that can be removed.
  auto workspace = command == "remove" ? read_members(**found) : load_workspace(**found);
  if (!workspace) {
    return std::unexpected(workspace.error());
  }
  for (const std::string& name : args.packages) {
    if (auto member = workspace->member(name); !member) {
      return std::unexpected(member.error());
    }
    if (std::ranges::find(scope.members, name) == scope.members.end()) {
      scope.members.push_back(name);
    }
  }
  if (scope.members.empty() && root != **found) {
    std::error_code error;
    for (const Member& member : workspace->members) {
      if (fs::equivalent(member_folder(**found, member.dir), root, error)) {
        scope.members.push_back(member.manifest.name);
      }
    }
  }
  root = **found;
  scope.workspace = std::move(*workspace);
  return scope;
}

// The one member that `run`, `add` and `remove` are about: at the root, the root's package.
Result<const Member*> one_member(const Scope& scope, const std::string& command) {
  const Workspace& workspace = *scope.workspace;
  if (scope.members.size() > 1) {
    return usage_error(ticked(tool + " " + command) + " takes one member, and `-p` names " +
                       std::to_string(scope.members.size()));
  }
  if (scope.members.size() == 1) {
    return workspace.member(scope.members.front());
  }
  if (const Member* package = workspace.at(".")) {
    return package;
  }
  std::string names;
  for (const Member& member : workspace.members) {
    names += (names.empty() ? "" : ", ") + member.manifest.name;
  }
  return usage_error("this workspace has no package at its root, so " +
                         ticked(tool + " " + command) + " needs a member",
                     "choose one with `-p <member>`: " + names);
}

// Whether `new` and `init` write AGENTS.md: not with `--no-agents`, nor with MUD_NO_AGENTS set.
bool write_agents(const Args& args) {
  const std::optional<std::string> variable = get_env(names::env_no_agents);
  return !args.no_agents && (!variable || variable->empty());
}

// --- Dispatch -----------------------------------------------------------------------------

Result<int> execute(const Args& args) {
  set_verbosity(args.quiet ? Verbosity::quiet
                           : args.verbose ? Verbosity::verbose : Verbosity::normal);
  const std::string& command = args.command;
  if (args.version) {
    return show(version_text());
  }
  if (args.help || command.empty()) {
    return show(usage(command));
  }

  const std::size_t accepted =
      command == "test" || command == "add" || command == "remove" || command == "update" ||
              command == "search"
          ? args.positional.max_size()
          : command == "new" || command == "help" || command == "info" || command == "completions" ||
                    command == "index"
                ? 1
                : 0;
  if (command == "install" && !args.positional.empty()) { // what npm and pip call `mud add`
    return usage_error("unexpected argument " + ticked(args.positional.front()),
                       "to add a library to the project, run " +
                           ticked(tool + " add " + args.positional.front()) + "; " +
                           ticked(tool + " install --prefix <folder>") + " installs what you built");
  }
  if (args.positional.size() > accepted) {
    return usage_error("unexpected argument " + ticked(args.positional[accepted]),
                       command == "run" ? "arguments for the program go after `--`; --bin names the "
                                          "executable to run"
                                        : "run " + ticked(tool + " help " + command) +
                                              " to see what it accepts");
  }
  if (command == "help") {
    const std::string topic = args.positional.empty() ? "" : args.positional.front();
    if (args.all) {
      if (!topic.empty()) {
        return usage_error("`--all` cannot be used with a command or topic",
                           "run " + ticked(tool + " help --all") + " alone");
      }
      return show(cli::all_help_pages());
    }
    if (topic.empty() ||
        std::find(std::begin(commands), std::end(commands), topic) != std::end(commands)) {
      return show(usage(topic));
    }
    if (const std::optional<std::string_view> page = cli::help_page(topic)) {
      return show(std::string(*page));
    }
    std::vector<std::string_view> known(std::begin(commands), std::end(commands));
    for (const cli::HelpTopic& page : cli::help_topics()) {
      known.push_back(page.name);
    }
    return usage_error("unknown command or help topic " + ticked(topic),
                       did_you_mean(topic, known) + "run " + ticked(tool + " help") +
                           " to see the commands and topics");
  }
  if (command == "index") {
    if (args.positional.empty() || args.positional.front() != "update") {
      return usage_error(args.positional.empty()
                             ? ticked(tool + " index") + " needs a subcommand"
                             : "unknown subcommand " + ticked(args.positional.front()),
                         "run " + ticked(tool + " index update") + " to fetch the index");
    }
    auto fetched = update_index();
    if (!fetched) {
      return std::unexpected(fetched.error());
    }
    status("Finished", "index at " + fetched->commit.substr(0, 10) + ", " +
                           std::to_string(fetched->entries) + " libraries");
    return 0;
  }

  std::error_code error;
  if (args.dir) {
    fs::current_path(*args.dir, error);
    if (error) {
      return usage_error("cannot use the folder " + ticked(*args.dir) + ": " + os_message(error),
                         "`-C` takes a folder that exists");
    }
  }
  const fs::path given = fs::current_path(error);
  if (error) {
    return fail("cannot find the current folder: " + os_message(error));
  }
  // CMake takes its folders in the case they have on disk, so `d:\app` for `D:\App` would give
  // one build two names for each of its files.
  const fs::path cwd = case_on_disk(given);
  if (cwd.native() != given.native()) {
    fs::current_path(cwd, error);
    if (error) {
      return fail("cannot use the folder " + cwd.string() + ": " + os_message(error));
    }
  }

  if (command == "new") {
    if (args.positional.empty()) {
      return usage_error(ticked(tool + " new") + " needs a package name",
                         "for example: " + tool + " new hello");
    }
    const std::string& name = args.positional.front();
    if (!valid_package_name(name)) {
      const fs::path path(name);
      const std::string last = path.filename().string();
      return usage_error("invalid package name " + ticked(name),
                         path.has_parent_path() && valid_package_name(last)
                             ? "a package is made in the folder you are in: run " +
                                   ticked(tool + " new " + last) + " in " + ticked(path.parent_path().string())
                             : name_rule);
    }
    if (args.lib) {
      if (auto checked = check_library_name(name, false); !checked) {
        return std::unexpected(checked.error());
      }
    }
    if (present(cwd / name)) {
      return usage_error("cannot create " + ticked(name) + ": it already exists",
                         "choose another name, or run " + ticked(tool + " init") + " inside it");
    }
    return create(cwd / name, name, args.lib, write_agents(args));
  }
  if (command == "init" && args.pure) {
    if (args.lib || args.isolated || args.name || !args.cmake_options.empty()) {
      return usage_error("`--pure` takes no other option of " + ticked(tool + " init"));
    }
    return init_pure(cwd);
  }
  if (command == "init") {
    std::error_code cmake_error;
    if (fs::is_regular_file(cwd / "CMakeLists.txt", cmake_error)) {
      const WrappedName name = wrapped_init_name(cwd, args.name);
      if (!valid_package_name(name.name)) {
        return usage_error("invalid package name " + ticked(name.name),
                           "choose one with `--name <name>`: " + name_rule);
      }
      // A project that does not use mud yet: what its configure finds today goes into the
      // manifest, so that it builds as before (docs/adopting.md).
      if (args.lib && args.isolated) {
        return usage_error("`--lib` and `--isolated` cannot be used together");
      }
      if (present(cwd / manifest_name) && args.isolated) {
        return usage_error("there is a " + manifest_name + " already",
                           "for an isolated build, take the `from-machine` line out of its [cmake]");
      }
      if (present(cwd / manifest_name) && !args.cmake_options.empty()) {
        return usage_error("there is a " + manifest_name + " already",
                           "put the options of the project's CMake in its [cmake] table: options = { " +
                               args.cmake_options.begin()->first + " = ... }");
      }
      const std::string text = wrapped_manifest_text(name.name, args.cmake_options);
      const auto manifest = parse_manifest(text, names::manifest);
      if (!manifest) {
        return std::unexpected(manifest.error());
      }
      if (present(cwd / manifest_name) || args.isolated) {
        return create_wrapped(cwd, name, text, write_agents(args));
      }
      auto adopted = adopt::observe_project(cwd, name.name, text, manifest->cmake_options);
      if (!adopted) {
        return std::unexpected(adopted.error());
      }
      if (auto created = create_wrapped(cwd, name, adopted->manifest, write_agents(args)); !created) {
        return created;
      }
      adopt::print_rows(adopted->rows);
      return 0;
    }
    if (!args.cmake_options.empty()) {
      return usage_error("`-D` gives an option to a project's own CMake, and there is no "
                         "CMakeLists.txt here");
    }
    const std::string name = args.name.value_or(cwd.filename().string());
    if (!valid_package_name(name)) {
      return usage_error("invalid package name " + ticked(name),
                         "choose one with `--name <name>`: " + name_rule);
    }
    if (args.lib) {
      if (auto checked = check_library_name(name, true); !checked) {
        return std::unexpected(checked.error());
      }
    }
    return create(cwd, name, args.lib, write_agents(args));
  }

  if (command == "doctor") {
    return cli::doctor_command();
  }
  if (command == "completions") {
    const std::string shell = args.positional.empty() ? "" : args.positional.front();
    if (const auto script = cli::completion_script(shell, completion_table())) {
      return show(*script);
    }
    return usage_error(shell.empty() ? ticked(tool + " completions") + " needs a shell"
                                     : "unknown shell " + ticked(shell),
                       "choose one of bash, zsh, fish and powershell");
  }
  if (command == "search") {
    return cli::search_command(args.positional);
  }
  if (command == "info") {
    if (args.positional.empty()) {
      return usage_error(ticked(tool + " info") + " needs a library name",
                         "for example: " + tool + " info fmt");
    }
    return cli::info_command(args.positional.front(), cwd);
  }

  if (command == "add") {
    if (args.positional.empty()) {
      return usage_error(ticked(tool + " add") + " needs a dependency name",
                         "for example: " + tool + " add fmt");
    }
    if ((args.git ? 1 : 0) + (args.url ? 1 : 0) + (args.path ? 1 : 0) > 1) {
      return usage_error("only one of `--git`, `--url` and `--path` may be used");
    }
    for (const auto& [flag, is_set] :
         {std::pair{"--git", args.git.has_value()}, std::pair{"--url", args.url.has_value()},
          std::pair{"--path", args.path.has_value()}}) {
      if (is_set && args.positional.size() > 1) {
        return usage_error(ticked(flag) + " says where one library comes from, and " +
                               std::to_string(args.positional.size()) + " are named",
                           "add that one with a command of its own: " + tool + " add <name> " +
                               flag + (args.path ? " <folder>" : " <url>"));
      }
    }
    if (args.from_machine) {
      if (args.git || args.url || args.path) {
        return usage_error("`--from-machine` says where a library comes from, and so does " +
                           ticked(args.git ? "--git" : args.url ? "--url" : "--path"));
      }
      for (const std::string& name : args.positional) {
        if (name.find('@') != std::string::npos) {
          return usage_error("`--from-machine` takes the version that this machine has",
                             "leave out " + ticked(name.substr(name.find('@'))));
        }
      }
    }
    if (args.ref_flags > 1) {
      return usage_error("at most one of `--tag`, `--branch` and `--rev` may be used");
    }
    if (args.ref_flags > 0 && !args.git) {
      const std::string_view ref_flag = args.tag ? "--tag" : args.branch ? "--branch" : "--rev";
      return usage_error(ticked(ref_flag) + " needs `--git`");
    }
    if (args.sha256 && !args.url) {
      return usage_error("`--sha256` needs `--url`");
    }
    if (args.rev && !is_hex(*args.rev, 40)) {
      return usage_error("`--rev` must be a full commit of 40 hexadecimal characters");
    }
    if (args.sha256 && !is_hex(*args.sha256, 64)) {
      return usage_error("`--sha256` must be 64 hexadecimal characters");
    }
  }
  if (command == "install" && args.prefix.empty()) {
    return usage_error(ticked(tool + " install") + " needs `--prefix <folder>`, where to install to",
                       "for example: " + tool + " install --prefix out");
  }
  if (command == "remove" && args.positional.empty()) {
    return usage_error(ticked(tool + " remove") + " needs at least one dependency name",
                       "for example: " + tool + " remove fmt");
  }

  fs::path refused;
  auto root = find_project_root(cwd, &refused);
  bool wrapped_no_manifest = false;
  // Wrapped mode without a manifest: a CMake project in the starting folder (wrapped.md,
  // "Choosing the mode"). `remove` and `update` still need a manifest.
  const bool accepts_cmake = command == "build" || command == "run" || command == "test" ||
                             command == "install" || command == "clean" || command == "add" || command == "tree" ||
                             command == "compare" ||
                             command == "status";
  if (!root && accepts_cmake) {
    std::error_code fs_error;
    fs::path start = fs::absolute(cwd, fs_error).lexically_normal();
    if (!start.has_filename() && start.has_relative_path()) {
      start = start.parent_path();
    }
    if (fs::is_regular_file(start / "CMakeLists.txt", fs_error)) {
      root = start;
      wrapped_no_manifest = true;
    }
  }
  if (!root && !refused.empty()) {
    return usage_error("no " + manifest_name + " found in " + ticked(cwd.string()) + ", and " +
                           ticked(refused.string()) + " is not used: it, or its folder, belongs "
                           "to another user",
                       "run " + tool + " in " + ticked(refused.parent_path().string()) +
                           " to use it, or run " + ticked(tool + " init") +
                           " to make this folder a project");
  }
  if (!root) {
    const std::string help =
        accepts_cmake
            ? "to start a project, run " + ticked(tool + " new <name>") + ", or " +
                  ticked(tool + " init") + " for this folder; to use one you have, go to the folder "
                  "with its CMakeLists.txt"
            : "run " + ticked(tool + " init") + " to make this folder a project, or " +
                  ticked(tool + " new <name>") + " to start one";
    return usage_error("no " + manifest_name + " found in " + ticked(cwd.string()) +
                           " or any folder above it",
                       help);
  }
  if (command == "clean" && !wrapped_no_manifest) {
    // Of a workspace, all of it. No manifest below its root is read: cleaning needs none.
    auto above = workspace_above(*root);
    if (!above) {
      return std::unexpected(above.error());
    }
    root = above->value_or(*root);
  }
  Scope scope;
  if (!wrapped_no_manifest && command != "clean") {
    auto found = find_scope(*root, command, args);
    if (!found) {
      return std::unexpected(found.error());
    }
    scope = std::move(*found);
  } else if (!args.packages.empty()) {
    return usage_error("`-p` selects a member of a workspace, and this is a CMake project with no " +
                       manifest_name);
  }
  const Workspace* const workspace = scope.workspace ? &*scope.workspace : nullptr;
  const Member* member = nullptr; // the one that `run`, `add` and `remove` are about
  if (workspace != nullptr && (command == "run" || command == "add" || command == "remove")) {
    auto one = one_member(scope, command);
    if (!one) {
      return std::unexpected(one.error());
    }
    member = *one;
    scope.members = {member->manifest.name};
  }
  if (command == "tree") {
    return cli::tree_command(*root, !wrapped_no_manifest, args.why, workspace, scope.members);
  }
  if (command == "clean") {
    if (auto cleaned = clean(*root); !cleaned) {
      return std::unexpected(cleaned.error());
    }
    return 0;
  }
  if (command == "add") {
    std::error_code fs_ignored;
    AddRequest request;
    request.project_root = *root;
    if (member != nullptr) {
      request.member = member->dir;
    }
    WrappedName wrapped_name;
    if (wrapped_no_manifest) {
      wrapped_name = wrapped_init_name(*root, std::nullopt);
      if (!valid_package_name(wrapped_name.name)) {
        return usage_error("cannot create " + manifest_name + ": invalid package name " +
                               ticked(wrapped_name.name),
                           "run " + ticked(tool + " init --name <name>") + " first: " + name_rule);
      }
      request.initial_manifest = adopt::open_manifest(*root, wrapped_manifest_text(wrapped_name.name));
    }
    for (const std::string& name : args.positional) {
      AddEntry entry;
      entry.name = name;
      entry.dev = args.dev;
      entry.from_machine = args.from_machine;
      entry.only = args.only;
      if (args.git) {
        entry.git = *args.git;
        if (args.tag) {
          entry.ref_kind = "tag";
          entry.ref = *args.tag;
        } else if (args.branch) {
          entry.ref_kind = "branch";
          entry.ref = *args.branch;
        } else if (args.rev) {
          entry.ref_kind = "rev";
          entry.ref = *args.rev;
        }
      } else if (args.url) {
        entry.url = *args.url;
        if (args.sha256) {
          entry.sha256 = *args.sha256;
        }
      } else if (args.path) {
        if (args.path->empty()) {
          return usage_error("`--path` needs a folder");
        }
        entry.path = (cwd / *args.path).lexically_normal(); // as the user's shell meant it
      } else if (workspace != nullptr && !args.from_machine) {
        // The name of a member means that member, as in Cargo.
        if (const Member* named = workspace->find(name); named != nullptr && named != member) {
          entry.path = member_folder(*root, named->dir);
          if (const auto used = load_used_package(entry.path, named->manifest)) {
            if (auto checked = check_has_library(member->manifest.name, name, *used); !checked) {
              return std::unexpected(checked.error());
            }
          }
        }
      }
      request.entries.push_back(std::move(entry));
    }
    // What has to move with them goes along in one step (wrapped.md, "Packages that move
    // together"). The last configure says what the project asks for.
    std::map<std::string, std::string> why;
    std::vector<std::string> doubts;
    if (workspace == nullptr && !args.git && !args.url && !args.path && !args.from_machine &&
        fs::is_regular_file(*root / "CMakeLists.txt", fs_ignored)) {
      VersionAsked asked = version_asked(*root, args.positional);
      if (asked.refused) {
        return std::unexpected(std::move(*asked.refused));
      }
      doubts = std::move(asked.doubts);
      for (const MovesAlong& other : packages_along(*root, args.positional)) {
        AddEntry entry;
        entry.name = other.package;
        entry.dev = args.dev;
        entry.only = args.only;
        entry.with = other.with;
        why[other.package] = other.why;
        request.entries.push_back(std::move(entry));
      }
    }
    auto added = add_dependencies(request);
    if (!added) {
      Error lacking = added.error();
      if (const auto outside = member_outside(*root, args.positional);
          lacking.index_lacks && workspace == nullptr && !outside.empty()) {
        lacking.help = outside;
      }
      return std::unexpected(std::move(lacking));
    }
    if (added->created_manifest) {
      status("Creating", wrapped_manifest_label(wrapped_name));
    }
    for (const Added& one : added->entries) {
      const auto reason = why.find(one.name);
      status("Adding", one.label + (one.from_machine ? " from this machine" : "") + " to " + one.table +
                           (args.only.empty() ? "" : ", " + only_text(args.only)) +
                           (one.in_place_of.empty() ? "" : ", in place of " + one.in_place_of) +
                           (one.settings_of.empty() ? "" : ", with the settings that " + ticked(one.settings_of) + " has") +
                           (reason == why.end() ? "" : ": " + reason->second));
      if (!one.buildable.empty()) {
        status("Note", ticked(tool + " add " + one.name) + " has " + tool + " build " + one.name + " " +
                           one.buildable + " for this project instead, which is the same on every "
                                           "machine");
      }
      for (const auto& [key, name] : one.moved_from_machine) {
        status("Removing", name + " from [cmake] " + key + ": " + one.name + " answers it now");
      }
      if (one.held) {
        say_held(*one.held);
      }
    }
    for (const std::string& doubt : doubts) {
      warning(doubt);
    }
    std::string kept;
    for (const Kept& one : added->kept) {
      kept += (kept.empty() ? "" : ", ") + one.label + " in " + one.table;
    }
    if (!kept.empty()) {
      status("Keeping", kept + ": already in " + manifest_name);
    }
    for (const Kept& one : added->kept) {
      if (one.table == "dev-dependencies" && !args.dev) {
        warning(ticked(one.name) + " is for tests only: to use it elsewhere, move its entry in " +
                manifest_name + " from [dev-dependencies] to [dependencies]");
      }
      if (!one.only.empty() && args.only.empty()) {
        const bool both = !one.only.profiles.empty() && !one.only.systems.empty();
        warning(ticked(one.name) + " is " + only_text(one.only) + ": to have it in every build, remove " +
                (both ? "`profiles` and `systems`" : one.only.systems.empty() ? "`profiles`" : "`systems`") +
                " from its entry in " + manifest_name);
      }
    }
    return 0;
  }
  if (command == "status") {
    return adopt::status(*root, workspace, scope.members);
  }
  if (command == "remove") {
    auto removed =
        remove_dependencies(*root, args.positional, member != nullptr ? member->dir : "");
    if (!removed) {
      return std::unexpected(removed.error());
    }
    for (const Removed& entry : *removed) {
      status("Removing", entry.name + " from " + entry.table +
                             (entry.with.empty() ? "" : ": it was added with " + entry.with));
      for (const auto& [key, name] : entry.back_to_machine) {
        status("Adding", name + " to [cmake] " + key + ": this machine answers it again");
      }
    }
    return 0;
  }
  if (command == "update") {
    auto updated = update_dependencies(*root, args.positional, built_packages(*root));
    if (!updated) {
      return std::unexpected(updated.error());
    }
    if (updated->changed.empty()) {
      status("Updating", "nothing: " + lockfile_name + " is up to date");
    }
    // Those of mud.toml that mud does not build; without a mud.toml, none.
    std::vector<Unbuilt> unbuilt;
    if (workspace != nullptr) {
      unbuilt = workspace->manifest.unbuilt;
    } else if (const auto manifest = load_manifest(*root / manifest_name)) {
      unbuilt = manifest->unbuilt;
    }
    for (const Updated& entry : updated->changed) {
      if (entry.after.empty()) {
        const bool elsewhere =
            std::ranges::find(unbuilt, entry.name, &Unbuilt::name) != unbuilt.end();
        status("Removing", entry.name + " from " + lockfile_name +
                               (elsewhere ? ": " + manifest_name + " has it as one that " + tool + " does not build"
                                              : ": no library of the project needs it any more"));
      } else if (entry.before.empty()) {
        const std::string_view now = label_detail(entry.name, entry.after);
        status("Updating", now.empty() ? entry.name : entry.name + " " + std::string(now));
      } else {
        const std::string_view old = label_detail(entry.name, entry.before);
        const std::string_view now = label_detail(entry.name, entry.after);
        status("Updating", entry.name + " " + std::string(old) +
                               (old == now ? ": the index builds or links it in another way now"
                                           : " -> " + std::string(now)));
      }
    }
    for (const Held& one : updated->held) {
      say_held(one);
    }
    return 0;
  }

  if (args.pure || command == "compare") {
    const std::string subject = command == "compare" ? ticked(tool + " compare") : "`--pure`";
    if (workspace != nullptr) {
      return usage_error(subject + " does not work in a workspace");
    }
    if (args.toolchain) {
      return usage_error(subject + " does not work with `--toolchain`");
    }
  }
  if (command == "compare") {
    return compare_command(*root, args.release ? ProfileName::release : ProfileName::dev, args.jobs);
  }

  BuildOptions options;
  options.project_root = *root;
  options.pure = args.pure;
  options.profile = args.release ? ProfileName::release : ProfileName::dev;
  options.jobs = args.jobs;
  options.members = scope.members;
  if (args.toolchain) {
    const fs::path file = (cwd / *args.toolchain).lexically_normal(); // as the user's shell meant it
    std::error_code file_error;
    if (!fs::is_regular_file(file, file_error)) {
      return usage_error("`--toolchain` names " + ticked(*args.toolchain) + ", which is not a file",
                         "it takes the path of a CMake toolchain file, from the current folder");
    }
    // As `[cmake] toolchain` writes it: relative to the project when it is in it.
    options.toolchain = path_inside(file, *root).value_or(file).generic_string();
  }
  if (command == "install") {
    options.install = true;
    options.profile = args.only.profiles == std::vector<std::string>{"dev"} ? ProfileName::dev
                                                                       : ProfileName::release;
    fs::path prefix = (cwd / args.prefix).lexically_normal();
    if (!prefix.has_filename() && prefix.has_relative_path()) {
      prefix = prefix.parent_path(); // `out/`
    }
    if (auto installed = install(options, prefix); !installed) {
      return std::unexpected(installed.error());
    }
    return 0;
  }
  if (command == "run") {
    return run(options, args.bin, args.program_args, cwd);
  }
  if (command == "test") {
    return test(options, args.positional);
  }
  if (auto built = build(options); !built) {
    return std::unexpected(built.error());
  }
  return 0;
}

} // namespace

// Run through the `pkg-config` link mud gives every dependency's build, and a project's where the
// machine has no pkg-config it may use (interception.md, "What the hook cannot see"): it reads
// the folders of PKG_CONFIG_PATH, then those of PKG_CONFIG_LIBDIR, and none of its own. In a
// dependency's build the library itself may set either, and only folders inside
// MUD_PKG_CONFIG_ROOTS count. In place of another on Linux it reads the platform's own .pc files:
// Debian's DBus1Config.cmake points pkg-config at the folder its dbus-1.pc is in, and at no other.
int run_pkg_config(int argc, char** argv) {
#ifdef _WIN32
  constexpr char separator = ';';
#else
  constexpr char separator = ':';
#endif
  const auto folders = [](std::string_view variable) {
    std::vector<fs::path> out;
    const std::string value = get_env(variable).value_or("");
    std::size_t start = 0;
    while (start <= value.size()) {
      const std::size_t end = std::min(value.find(separator, start), value.size());
      if (end > start) {
        out.emplace_back(value.substr(start, end - start));
      }
      start = end + 1;
    }
    return out;
  };
  const std::vector<fs::path> roots = folders(names::env_pkg_config_roots);
  std::vector<fs::path> dirs;
  bool left_out = false;
  for (const char* variable : {"PKG_CONFIG_PATH", "PKG_CONFIG_LIBDIR"}) {
    for (fs::path& dir : folders(variable)) {
      if (roots.empty() || std::ranges::any_of(roots, [&](const fs::path& root) {
            return resolves_inside(dir, root);
          })) {
        dirs.push_back(std::move(dir));
      } else {
        left_out = true;
      }
    }
  }
  for (const fs::path& root : roots) {
    const fs::path system = system_pc_dir(root);
    std::error_code error;
    if (left_out && fs::is_directory(system, error) &&
        std::ranges::find(dirs, system) == dirs.end()) {
      dirs.push_back(system);
    }
  }
  const PkgConfigOutput output = pkg_config_program(
      {argv + 1, argv + argc}, dirs,
      {get_env("PKG_CONFIG_ALLOW_SYSTEM_CFLAGS").has_value(),
       get_env("PKG_CONFIG_ALLOW_SYSTEM_LIBS").has_value()});
  std::fwrite(output.out.data(), 1, output.out.size(), stdout);
  std::fwrite(output.err.data(), 1, output.err.size(), stderr);
  return output.exit_code;
}

int run_cli(int argc, char** argv) {
  if (argc > 0 && fs::path(argv[0]).stem() == pkg_config_program_name) {
    return run_pkg_config(argc, argv);
  }
  const Utf8Console console;
  const Result<int> code = [&]() -> Result<int> {
    // A module returns its errors; what it throws is a fault of mud's own, which must not end it
    // without a word.
    try {
      auto args = parse(argc, argv);
      return args ? execute(*args) : std::unexpected(args.error());
    } catch (const std::exception& fault) {
      return fail(std::string(names::tool) + " stopped at a fault of its own: " + fault.what(),
                  "please report it, with the output of the same command with `-v`: "
                  "https://github.com/flicksell/mudskipper/issues");
    }
  }();
  if (!code) {
    Error error = code.error();
    if (error.help.empty()) {
      error.help = network_help(error.message);
    }
    if (error.help.empty()) {
      error.help = disk_help(error.message);
    }
    if (error.index_lacks && newer_index_waits()) {
      error.help += (error.help.empty() ? "" : "; ") +
                    ("the newest index may have it, and needs a newer " + std::string(names::tool) +
                     ": " + how_to_update());
    }
    print_error(error);
    return code.error().exit_code;
  }
  return *code;
}

} // namespace mud
