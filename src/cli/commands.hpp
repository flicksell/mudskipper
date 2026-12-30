// What the command files of the cli module share: one function per command or per piece of
// text, called by the dispatch in cli.cpp. Rules: docs/contracts/cli.md. No other module
// includes this.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "manifest/workspace.hpp"
#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud::cli {

// The text of AGENTS.md for a new project (cli.md, `mud new` and `mud init`): for a project of
// mud's own layout, or for a wrapped one whose CMake files are its own.
std::string agents_text(std::string_view name, bool wrapped);

// One page of `mud help <topic>`: the file docs/help/<topic>.txt, whose first line is
// "<topic>: <summary>".
struct HelpTopic {
  std::string_view name;
  std::string_view summary;
  std::string_view text;
};

// Every page, sorted by name.
std::vector<HelpTopic> help_topics();
// The page of that topic, or nullopt when there is none.
std::optional<std::string_view> help_page(std::string_view name);
// Every page, in the order of help_topics(), with an empty line between two.
std::string all_help_pages();
// One line per topic, "  <topic>  <summary>", for `mud help`.
std::string help_topic_list();

// How a library is built, as `mud search` and `mud info` show it: "cmake", "sources" or
// "commands".
std::string build_kind(const Settings& settings);

// `mud search [<word>...]` and `mud info <name>[@<version>]`, printing on stdout. Return the exit code.
Result<int> search_command(const std::vector<std::string>& words);
Result<int> info_command(std::string_view name, const std::filesystem::path& cwd);

// `mud tree [--why <name>]` for the project at `root`, which has a mud.toml unless it is a
// wrapped project without one. For `workspace`, when it is one, a tree of each of `members`, or
// of every member when that is empty. Builds nothing. Returns the exit code.
Result<int> tree_command(const std::filesystem::path& root, bool has_manifest,
                         const std::optional<std::string>& why, const Workspace* workspace,
                         const std::vector<std::string>& members);

// What a completion script completes: the command names, the flags every command takes, and
// for each command its own flags and the fixed words it takes as arguments.
struct CompletionTable {
  std::vector<std::string_view> commands;
  std::vector<std::string_view> global_flags;
  std::map<std::string_view, std::vector<std::string_view>> words;
};

// The shells `mud completions` writes for: bash, zsh, fish, powershell.
const std::vector<std::string_view>& completion_shells();
// The script for `shell`, or nullopt for a shell that is not one of those.
std::optional<std::string> completion_script(std::string_view shell,
                                             const CompletionTable& table);

// `mud doctor`: one line per check on stdout. Fails when a check that makes building
// impossible fails.
Result<int> doctor_command();

} // namespace mud::cli
