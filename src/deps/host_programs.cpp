#include "deps/host_programs.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>

namespace mud::deps {
namespace {

constexpr std::size_t npos = std::string_view::npos;

// The same text with '/' for '\': as long as before, so that a place in one is that in the other.
std::string slashed(std::string_view text) {
  std::string out(text);
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

// Whether a path or a name that ends before `rest` ends there.
bool ends(std::string_view rest) {
  return rest.empty() || std::string_view(" \t\r\n\"'&;|<>)").find(rest.front()) != npos;
}

// Calls `use(line, begin, end)` with each part of a command line, as `&&` joins them, but those
// that copy files: what they copy is what the build makes.
void each_command(std::string_view line, const std::function<void(std::size_t, std::size_t)>& use) {
  for (std::size_t begin = 0; begin <= line.size();) {
    const std::size_t end = std::min(line.find(" && ", begin), line.size());
    const std::string_view part = line.substr(begin, end - begin);
    const bool copies = std::ranges::any_of(
        std::vector<std::string_view>{" -E copy", " -E create_symlink", " -E create_hardlink",
                                      " -E rename"},
        [&](std::string_view word) { return part.find(word) != npos; });
    if (!copies) {
      use(begin, end);
    }
    begin = end + 4;
  }
}

void each_line(std::string_view text, const std::function<void(std::string_view)>& use) {
  while (!text.empty()) {
    const std::size_t end = std::min(text.find('\n'), text.size());
    use(text.substr(0, end));
    text.remove_prefix(std::min(end + 1, text.size()));
  }
}

// One place of a command that names a program: `size` characters at `at`.
struct Place {
  std::size_t at;
  std::size_t size;
  bool bare; // the name of the target alone
};

// Where the command line `line`, with '/' in its paths, names `program`.
std::vector<Place> places_of(const OwnProgram& program, std::string_view line,
                             const std::string& build_dir, const std::string& emulator) {
  std::vector<Place> places;
  const std::string file = build_dir + "/" + program.file;
  each_command(line, [&](std::size_t begin, std::size_t end) {
    const std::string_view part = line.substr(0, end);
    const std::size_t first = begin + (part.substr(begin).starts_with('"') ? 1 : 0);
    if (!emulator.empty() && part.substr(first).starts_with(emulator) &&
        ends(part.substr(first + emulator.size()))) {
      return;
    }
    if (part.substr(begin).starts_with(program.target) &&
        ends(part.substr(begin + program.target.size()))) {
      places.push_back({begin, program.target.size(), true});
    }
    for (std::size_t at = part.find(file, begin); at != npos; at = part.find(file, at + 1)) {
      if (ends(part.substr(at + file.size()))) {
        places.push_back({at, file.size(), false});
      }
    }
  });
  return places;
}

// `text` as Ninja writes it in a command, or in a list of files.
std::string for_ninja(std::string_view text, bool in_list) {
  std::string out;
  for (const char c : text) {
    if (c == '$' || (in_list && (c == ' ' || c == ':'))) {
      out += '$';
    }
    out += c;
  }
  return out;
}

// `build a.c | b.c: CUSTOM_COMMAND in | implicit || order` with `files` among its implicit inputs.
std::string with_inputs(std::string_view statement, const std::set<std::string>& files) {
  std::string_view ending;
  if (statement.ends_with('\r')) {
    ending = "\r";
    statement.remove_suffix(1);
  }
  std::size_t inputs = 0;
  while (inputs < statement.size() && statement[inputs] != ':') {
    inputs += statement[inputs] == '$' ? 2 : 1;
  }
  inputs = std::min(inputs, statement.size());
  const std::size_t order = std::min(statement.find(" || ", inputs), statement.size());
  std::string added = statement.substr(inputs, order - inputs).find(" | ") == npos ? " |" : "";
  for (const std::string& file : files) {
    added += " " + for_ninja(file, true);
  }
  return std::string(statement.substr(0, order)) + added + std::string(statement.substr(order)) +
         std::string(ending);
}

} // namespace

std::vector<OwnProgram> own_programs(std::string_view build_ninja) {
  std::vector<OwnProgram> programs;
  std::string_view target;
  each_line(build_ninja, [&](std::string_view line) {
    if (line.ends_with('\r')) {
      line.remove_suffix(1);
    }
    constexpr std::string_view heading = "# Link build statements for EXECUTABLE target ";
    if (line.starts_with(heading)) {
      target = line.substr(heading.size());
      return;
    }
    if (target.empty() || !line.starts_with("build ") ||
        line.find("_EXECUTABLE_LINKER__") == npos) {
      return;
    }
    // `build bin/tool.exe | bin/tool.lib: CXX_EXECUTABLE_LINKER__tool_Debug ...`, with `$` before
    // a space or a colon of a name.
    std::string file;
    for (std::size_t i = 6; i < line.size() && line[i] != ' ' && line[i] != ':'; ++i) {
      if (line[i] == '$' && i + 1 < line.size()) {
        ++i;
      }
      file += line[i];
    }
    programs.push_back({std::string(target), slashed(file)});
    target = {};
  });
  return programs;
}

std::set<std::string> own_programs_used(std::string_view commands,
                                        const std::vector<OwnProgram>& programs,
                                        std::string_view build_dir, std::string_view emulator) {
  std::set<std::string> used;
  const std::string folder = slashed(build_dir);
  each_line(slashed(commands), [&](std::string_view line) {
    for (const OwnProgram& program : programs) {
      if (!used.contains(program.target) && !places_of(program, line, folder, slashed(emulator)).empty()) {
        used.insert(program.target);
      }
    }
  });
  return used;
}

std::set<std::string> programs_used_of(std::string_view commands, std::string_view prefix) {
  std::set<std::string> used;
  const std::string folder = slashed(prefix) + "/";
  each_line(slashed(commands), [&](std::string_view line) {
    each_command(line, [&](std::size_t begin, std::size_t end) {
      const std::string_view part = line.substr(begin, end - begin);
      for (std::size_t at = part.find(folder); at != npos; at = part.find(folder, at + 1)) {
        std::size_t stop = at + folder.size();
        while (!ends(part.substr(stop))) {
          ++stop;
        }
        const std::string_view file = part.substr(at + folder.size(), stop - at - folder.size());
        const std::string_view name = file.substr(file.rfind('/') == npos ? 0 : file.rfind('/') + 1);
        const std::string within = "/" + std::string(file.substr(0, file.size() - name.size()));
        const bool of_programs = std::ranges::any_of(
            std::vector<std::string_view>{"/bin/", "/sbin/", "/libexec/", "/tools/"},
            [&](std::string_view one) { return within.find(one) != npos; });
        const bool library = name.ends_with(".dll") || name.ends_with(".lib") ||
                             name.ends_with(".a") || name.ends_with(".so");
        if (of_programs && !library && !name.empty()) {
          used.insert(std::string(file));
        }
      }
    });
  });
  return used;
}

std::string with_programs(std::string_view build_ninja, const std::vector<OwnProgram>& programs,
                          std::string_view build_dir,
                          const std::map<std::string, std::string>& made,
                          std::string_view emulator) {
  const std::string folder = slashed(build_dir);
  std::string out;
  out.reserve(build_ninja.size());
  std::size_t statement = npos; // where in `out` the last `build` line begins
  std::set<std::string> inputs;  // what the commands below it start
  const auto end_statement = [&] {
    if (!inputs.empty() && statement != npos) {
      const std::size_t size = std::min(out.find('\n', statement), out.size()) - statement;
      out.replace(statement, size, with_inputs(out.substr(statement, size), inputs));
    }
    inputs.clear();
  };
  while (!build_ninja.empty()) {
    const std::size_t end = std::min(build_ninja.find('\n'), build_ninja.size());
    std::string_view line = build_ninja.substr(0, end);
    build_ninja.remove_prefix(end);
    if (line.starts_with("build ")) {
      end_statement();
      statement = out.size();
    }
    std::string_view command;
    for (const std::string_view key : {"  COMMAND = ", "  POST_BUILD = ", "  PRE_LINK = "}) {
      if (line.starts_with(key)) {
        command = line.substr(key.size());
      }
    }
    if (!command.empty()) {
      const std::string plain = slashed(command);
      std::map<std::size_t, std::pair<std::size_t, std::string>> changes;
      for (const OwnProgram& program : programs) {
        const auto file = made.find(program.target);
        if (file == made.end()) {
          continue;
        }
        for (const Place& place : places_of(program, plain, folder, slashed(emulator))) {
          // A file with a space in its path is in quotes already, and a bare name is not.
          const bool quote = place.bare && file->second.find_first_of(" ()&;'") != npos;
          changes[place.at] = {
              place.size, for_ninja(quote ? '"' + file->second + '"' : file->second, false)};
          // One that this build makes is known to Ninja by its place in the build folder.
          const std::string made_here = slashed(file->second);
          inputs.insert(made_here.starts_with(folder + "/") ? made_here.substr(folder.size() + 1)
                                                            : file->second);
        }
      }
      out += line.substr(0, line.size() - command.size());
      std::size_t at = 0;
      for (const auto& [place, change] : changes) {
        out += command.substr(at, place - at);
        out += change.second;
        at = place + change.first;
      }
      line = command.substr(at);
    }
    out += line;
    if (!build_ninja.empty()) {
      out += '\n';
      build_ninja.remove_prefix(1);
    }
  }
  end_statement();
  return out;
}

} // namespace mud::deps
