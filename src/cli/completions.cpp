// `mud completions <shell>`: a completion script made from the command table of cli.cpp.
// Rules: docs/contracts/cli.md, `mud completions`.
#include "cli/commands.hpp"

#include <string>

#include "util/names.hpp"

namespace mud::cli {
namespace {

// The words separated by spaces, or with `powershell` quoted and separated by commas.
std::string words(const std::vector<std::string_view>& list, bool powershell = false) {
  std::string text;
  for (const std::string_view word : list) {
    if (powershell) {
      text += (text.empty() ? "'" : ", '") + std::string(word) + "'";
    } else {
      text += (text.empty() ? "" : " ") + std::string(word);
    }
  }
  return text;
}

// What may follow `command`: its words, then the flags every command takes.
std::vector<std::string_view> after(const CompletionTable& table, std::string_view command) {
  std::vector<std::string_view> list;
  if (const auto found = table.words.find(command); found != table.words.end()) {
    list = found->second;
  }
  list.insert(list.end(), table.global_flags.begin(), table.global_flags.end());
  return list;
}

std::vector<std::string_view> first(const CompletionTable& table) {
  std::vector<std::string_view> list = table.commands;
  list.insert(list.end(), table.global_flags.begin(), table.global_flags.end());
  return list;
}

std::string bash(const CompletionTable& table, const std::string& tool) {
  std::string cases = "    \"\") words=\"" + words(first(table)) + "\" ;;\n";
  for (const std::string_view command : table.commands) {
    cases += "    " + std::string(command) + ") words=\"" + words(after(table, command)) +
             "\" ;;\n";
  }
  return "# bash completion for " + tool + ". Load it with: eval \"$(" + tool +
         " completions bash)\"\n"
         "_" + tool + "() {\n"
         "  local cur=\"${COMP_WORDS[COMP_CWORD]}\" command=\"\" words=\"\" i\n"
         "  for ((i = 1; i < COMP_CWORD; i++)); do\n"
         "    case \"${COMP_WORDS[i]}\" in\n"
         "      -C) ((i++)) ;;\n"
         "      -*) ;;\n"
         "      *) command=\"${COMP_WORDS[i]}\"; break ;;\n"
         "    esac\n"
         "  done\n"
         "  case \"$command\" in\n" + cases +
         "  esac\n"
         "  COMPREPLY=($(compgen -W \"$words\" -- \"$cur\"))\n"
         "}\n"
         "complete -o default -F _" + tool + " " + tool + "\n";
}

std::string zsh(const CompletionTable& table, const std::string& tool) {
  std::string cases = "    \"\") candidates=(" + words(first(table)) + ") ;;\n";
  for (const std::string_view command : table.commands) {
    cases += "    " + std::string(command) + ") candidates=(" + words(after(table, command)) +
             ") ;;\n";
  }
  return "#compdef " + tool + "\n"
         "# zsh completion for " + tool + ". Load it with: source <(" + tool +
         " completions zsh)\n"
         "_" + tool + "() {\n"
         "  local command=\"\" i\n"
         "  local -a candidates\n"
         "  for ((i = 2; i < CURRENT; i++)); do\n"
         "    case \"${words[i]}\" in\n"
         "      -C) ((i++)) ;;\n"
         "      -*) ;;\n"
         "      *) command=\"${words[i]}\"; break ;;\n"
         "    esac\n"
         "  done\n"
         "  case \"$command\" in\n" + cases +
         "  esac\n"
         "  compadd -- $candidates\n"
         "  _files\n"
         "}\n"
         "if [[ \"${zsh_eval_context[-1]}\" == loadautofunc ]]; then\n"
         "  _" + tool + " \"$@\"\n"
         "else\n"
         "  compdef _" + tool + " " + tool + "\n"
         "fi\n";
}

std::string fish(const CompletionTable& table, const std::string& tool) {
  std::string text = "# fish completion for " + tool + ". Load it with: " + tool +
                     " completions fish | source\n"
                     "complete -c " + tool + " -n __fish_use_subcommand -a \"" +
                     words(table.commands) + "\"\n";
  const auto flag = [&](std::string_view condition, std::string_view word) {
    std::string line = "complete -c " + tool;
    if (!condition.empty()) {
      line += " -n \"__fish_seen_subcommand_from " + std::string(condition) + "\"";
    }
    if (word.starts_with("--")) {
      line += " -l " + std::string(word.substr(2));
    } else if (word.starts_with("-")) {
      line += " -s " + std::string(word.substr(1));
    } else {
      line += " -a " + std::string(word);
    }
    return line + "\n";
  };
  for (const std::string_view word : table.global_flags) {
    text += flag("", word);
  }
  for (const auto& [command, list] : table.words) {
    for (const std::string_view word : list) {
      text += flag(command, word);
    }
  }
  return text;
}

std::string powershell(const CompletionTable& table, const std::string& tool) {
  std::string cases = "    '' { @(" + words(first(table), true) + ") }\n";
  for (const std::string_view command : table.commands) {
    cases += "    '" + std::string(command) + "' { @(" + words(after(table, command), true) +
             ") }\n";
  }
  return "# PowerShell completion for " + tool + ". Load it with: " + tool +
         " completions powershell | Out-String | Invoke-Expression\n"
         "Register-ArgumentCompleter -Native -CommandName " + tool +
         " -ScriptBlock {\n"
         "  param($wordToComplete, $commandAst, $cursorPosition)\n"
         "  $before = @($commandAst.CommandElements | Select-Object -Skip 1 |\n"
         "    Where-Object { $_.Extent.EndOffset -lt $cursorPosition } |\n"
         "    ForEach-Object { $_.ToString() })\n"
         "  $command = ''\n"
         "  for ($i = 0; $i -lt $before.Count; $i++) {\n"
         "    if ($before[$i] -eq '-C') { $i++; continue }\n"
         "    if ($before[$i].StartsWith('-')) { continue }\n"
         "    $command = $before[$i]; break\n"
         "  }\n"
         "  $candidates = switch ($command) {\n" + cases +
         "    default { @() }\n"
         "  }\n"
         "  $candidates | Where-Object { $_ -like \"$wordToComplete*\" } | ForEach-Object {\n"
         "    [System.Management.Automation.CompletionResult]::new($_, $_, 'ParameterValue', $_)\n"
         "  }\n"
         "}\n";
}

} // namespace

const std::vector<std::string_view>& completion_shells() {
  static const std::vector<std::string_view> shells = {"bash", "zsh", "fish", "powershell"};
  return shells;
}

std::optional<std::string> completion_script(std::string_view shell,
                                             const CompletionTable& table) {
  const std::string tool(names::tool);
  if (shell == "bash") {
    return bash(table, tool);
  }
  if (shell == "zsh") {
    return zsh(table, tool);
  }
  if (shell == "fish") {
    return fish(table, tool);
  }
  if (shell == "powershell") {
    return powershell(table, tool);
  }
  return std::nullopt;
}

} // namespace mud::cli
