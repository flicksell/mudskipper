// Argument parsing, command dispatch and all user-facing text. Rules: docs/contracts/cli.md.
#include "cli/cli.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "driver/driver.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/result.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

const std::string tool(names::tool);
const std::string manifest_name(names::manifest);

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::unexpected<Error> usage_error(std::string message, std::string help = {}) {
  return fail(std::move(message), std::move(help), exit_usage);
}

// --- Arguments ----------------------------------------------------------------------------

constexpr std::string_view commands[] = {"new", "init", "build", "run", "test", "clean", "help"};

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
      {"--release", false, {"build", "run", "test"}},
      {"-j", true, {"build", "run", "test"}},
      {"--jobs", true, {"build", "run", "test"}},
      {"--bin", true, {"run"}},
      {"--lib", false, {"new", "init"}},
      {"--name", true, {"init"}},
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
  std::string bin;
  bool lib = false;
  std::optional<std::string> name;
  std::vector<std::string> positional;   // what follows the command and is not a flag
  std::vector<std::string> program_args; // `run`: what follows `--`
};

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
                           "run " + ticked(tool + " help") + " to see the commands");
      }
      continue;
    }

    // `--flag=value` and `-j4` carry their value with them.
    std::string_view name = arg;
    std::optional<std::string_view> attached;
    if (arg.starts_with("--")) {
      if (const std::size_t equals = arg.find('='); equals != std::string_view::npos) {
        name = arg.substr(0, equals);
        attached = arg.substr(equals + 1);
      }
    } else if (arg.starts_with("-j") && arg.size() > 2) {
      name = "-j";
      attached = arg.substr(2);
    }

    const auto flag = std::find_if(flags().begin(), flags().end(),
                                   [&](const Flag& known) { return known.name == name; });
    if (flag == flags().end()) {
      return usage_error("unknown flag " + ticked(name),
                         "run " + ticked(tool + " help") + " to see what is accepted");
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
    } else if (name == "--bin") {
      args.bin = value;
    } else if (name == "--lib") {
      args.lib = true;
    } else if (name == "--name") {
      args.name = value;
    }
  }

  if (args.quiet && args.verbose) {
    return usage_error("`-q` and `-v` cannot be used together");
  }
  return args;
}

// --- Help ---------------------------------------------------------------------------------

std::string usage(std::string_view command) {
  const std::string build_flags = "      --release      Use the release profile\n"
                                  "  -j, --jobs <n>     Parallel build jobs, 1 or more\n";
  if (command == "new") {
    return "Usage: " + tool + " new <name> [--lib]\n\n"
           "Creates the folder <name> with " + manifest_name +
           ", a starter source file and .gitignore.\n\n"
           "Options:\n"
           "      --lib          Create a library with a test instead of an application\n";
  }
  if (command == "init") {
    return "Usage: " + tool + " init [--lib] [--name <name>]\n\n"
           "Creates " + manifest_name +
           ", a starter source file and .gitignore in the current folder.\n"
           "Files that already exist are left alone.\n\n"
           "Options:\n"
           "      --lib          Create a library with a test instead of an application\n"
           "      --name <name>  The package name. Default: the name of the folder\n";
  }
  if (command == "build") {
    return "Usage: " + tool + " build [--release] [-j <n>]\n\n"
           "Builds every target of the project.\n\n"
           "Options:\n" + build_flags;
  }
  if (command == "run") {
    return "Usage: " + tool + " run [--bin <name>] [--release] [-j <n>] [-- <args>...]\n\n"
           "Builds, then runs an executable in the current folder. What follows `--` is\n"
           "passed to the program, and " + tool + " exits with the program's exit code.\n\n"
           "Options:\n"
           "      --bin <name>   The executable to run, when the project has several\n" +
           build_flags;
  }
  if (command == "test") {
    return "Usage: " + tool + " test [<name>...] [--release] [-j <n>]\n\n"
           "Builds, then runs the tests: all of them, or only the ones named.\n\n"
           "Options:\n" + build_flags;
  }
  if (command == "clean") {
    return "Usage: " + tool + " clean\n\n"
           "Deletes " + std::string(names::project_dir) +
           "/ and compile_commands.json from the project.\n";
  }
  if (command == "help") {
    return "Usage: " + tool + " help [<command>]\n\n"
           "Shows how to use " + tool + ", or one of its commands.\n";
  }
  return tool + " " + MUD_VERSION + ": builds C and C++ projects\n\n"
         "Usage: " + tool + " [-C <dir>] [-v | -q] <command> [<arguments>]\n\n"
         "Commands:\n"
         "  new <name>        Create a project in a new folder\n"
         "  init              Create a project in the current folder\n"
         "  build             Build every target\n"
         "  run               Build, then run an executable\n"
         "  test              Build, then run the tests\n"
         "  clean             Delete what " + tool + " generated\n"
         "  help [<command>]  Show this text, or how to use one command\n\n"
         "Options:\n"
         "  -C <dir>          Act as if started in <dir>\n"
         "  -v, --verbose     Show the commands " + tool + " runs and full compiler command lines\n"
         "  -q, --quiet       Print nothing but errors and the program's own output\n"
         "      --help        Show this text\n"
         "      --version     Print the version\n";
}

int print(const std::string& text) {
  std::fwrite(text.data(), 1, text.size(), stdout);
  std::fflush(stdout);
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

std::unexpected<Error> keyword_library_error(std::string_view name, std::string_view ns,
                                             bool for_init) {
  const std::string reason =
      ns == name ? "it is a C++ keyword" : "namespace " + ticked(ns) + " is a C++ keyword";
  return usage_error("cannot use " + ticked(name) + " for a library: " + reason,
                     for_init ? "choose another name with `--name <name>`"
                              : "choose another name");
}

bool present(const fs::path& path) {
  std::error_code ignored;
  return fs::exists(fs::symlink_status(path, ignored)); // a dangling link exists too
}

// Writes the starter project into `folder`. A file that is already there is left alone.
Result<int> create(const fs::path& folder, const std::string& name, bool lib) {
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
    files.emplace_back("tests/add.cpp", "#include \"" + header + "\"\n\n"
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

  status("Creating", (lib ? "library " : "application ") + ticked(name));
  for (const auto& [path, content] : files) {
    if (present(folder / path)) {
      continue;
    }
    if (auto written = write_file(folder / path, content); !written) {
      return std::unexpected(written.error());
    }
  }
  return 0;
}

// --- Dispatch -----------------------------------------------------------------------------

Result<int> execute(const Args& args) {
  set_verbosity(args.quiet ? Verbosity::quiet
                           : args.verbose ? Verbosity::verbose : Verbosity::normal);
  const std::string& command = args.command;
  if (args.version) {
    return print(tool + " " + MUD_VERSION + "\n");
  }
  if (args.help || command.empty()) {
    return print(usage(command));
  }

  const std::size_t accepted = command == "test"                        ? args.positional.max_size()
                               : command == "new" || command == "help" ? 1
                                                                       : 0;
  if (args.positional.size() > accepted) {
    return usage_error("unexpected argument " + ticked(args.positional[accepted]),
                       command == "run" ? "arguments for the program go after `--`"
                                        : "run " + ticked(tool + " help " + command) +
                                              " to see what it accepts");
  }
  if (command == "help") {
    const std::string topic = args.positional.empty() ? "" : args.positional.front();
    if (!topic.empty() &&
        std::find(std::begin(commands), std::end(commands), topic) == std::end(commands)) {
      return usage_error("unknown command " + ticked(topic),
                         "run " + ticked(tool + " help") + " to see the commands");
    }
    return print(usage(topic));
  }

  std::error_code error;
  if (args.dir) {
    fs::current_path(*args.dir, error);
    if (error) {
      return usage_error("cannot use the folder " + ticked(*args.dir) + ": " + error.message(),
                         "`-C` takes a folder that exists");
    }
  }
  const fs::path cwd = fs::current_path(error);
  if (error) {
    return fail("cannot find the current folder: " + error.message());
  }

  if (command == "new") {
    if (args.positional.empty()) {
      return usage_error(ticked(tool + " new") + " needs a package name",
                         "for example: " + tool + " new hello");
    }
    const std::string& name = args.positional.front();
    if (!valid_package_name(name)) {
      return usage_error("invalid package name " + ticked(name), name_rule);
    }
    if (args.lib) {
      if (const std::string ns = namespace_of(name); is_cpp_keyword(ns)) {
        return keyword_library_error(name, ns, false);
      }
    }
    if (present(cwd / name)) {
      return usage_error("cannot create " + ticked(name) + ": it already exists",
                         "choose another name, or run " + ticked(tool + " init") + " inside it");
    }
    return create(cwd / name, name, args.lib);
  }
  if (command == "init") {
    const std::string name = args.name.value_or(cwd.filename().string());
    if (!valid_package_name(name)) {
      return usage_error("invalid package name " + ticked(name),
                         "choose one with `--name <name>`: " + name_rule);
    }
    if (args.lib) {
      if (const std::string ns = namespace_of(name); is_cpp_keyword(ns)) {
        return keyword_library_error(name, ns, true);
      }
    }
    return create(cwd, name, args.lib);
  }

  const auto root = find_project_root(cwd);
  if (!root) {
    return usage_error("no " + manifest_name + " found in " + ticked(cwd.string()) +
                           " or any folder above it",
                       "run " + ticked(tool + " init") + " to make this folder a project, or " +
                           ticked(tool + " new <name>") + " to start one");
  }
  if (command == "clean") {
    if (auto cleaned = clean(*root); !cleaned) {
      return std::unexpected(cleaned.error());
    }
    return 0;
  }

  BuildOptions options;
  options.project_root = *root;
  options.profile = args.release ? ProfileName::release : ProfileName::dev;
  options.jobs = args.jobs;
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

int run_cli(int argc, char** argv) {
  auto args = parse(argc, argv);
  const Result<int> code = args ? execute(*args) : std::unexpected(args.error());
  if (!code) {
    print_error(code.error());
    return code.error().exit_code;
  }
  return *code;
}

} // namespace mud
