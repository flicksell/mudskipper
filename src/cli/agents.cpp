// AGENTS.md: how a project made by `mud new` or `mud init` is built and changed, written for
// whoever changes it. Rules: docs/contracts/cli.md, `mud new` and `mud init`.
#include "cli/commands.hpp"

#include "util/names.hpp"

namespace mud::cli {

std::string agents_text(std::string_view name, bool wrapped) {
  const std::string tool(names::tool);
  const std::string manifest(names::manifest);
  const std::string lockfile(names::lockfile);
  const std::string project_dir(names::project_dir);
  std::string text = "# " + std::string(name) + "\n\n";
  if (wrapped) {
    text += "This project is built with " + tool + ", a build and package tool for C and C++. "
            "Its build is its\nown CMake files, unchanged: " + tool +
            " configures them with its compiler settings and\nsupplies the libraries listed in "
            "`" + manifest + "`.\n\n"
            "- Build with `" + tool + " build`, run a program with `" + tool +
            " run` (`--bin <target>` when there are\n  several) and the tests with `" + tool +
            " test`.\n"
            "- Targets and their sources are defined in the CMake files, as before.\n"
            "- Add a library with `" + tool + " add <name>`; look for one with `" + tool +
            " search <text>`. The\n  project's own `find_package` and `FetchContent` calls for "
            "it are then answered by " + tool + ".\n"
            "- CMake options of the project go in `" + manifest + "` under `[cmake] options`.\n"
            "- Do not run `cmake` on the build folder directly and do not edit anything under\n"
            "  `" + project_dir + "/`: " + tool + " writes it.\n"
            "- `" + lockfile + "` pins each library's exact source. Commit it; `" + tool +
            " add`, `" + tool + " remove`\n  and `" + tool + " update` change it.\n"
            "- `" + tool + " help existing-cmake` explains how " + tool +
            " drives this project; `" + tool + " help <topic>`\n  has the rest of the "
            "reference.\n";
    return text;
  }
  text += "This project is built with " + tool + ", a build and package tool for C and C++ "
          "that drives\nCMake. `" + manifest + "` describes it; `" + lockfile +
          "` pins the exact source of each library.\n\n"
          "- Build with `" + tool + " build` (`--release` for an optimised build), run the "
          "program with\n  `" + tool + " run` (its arguments after `--`) and the tests with `" +
          tool + " test`.\n"
          "- Add a library with `" + tool + " add <name>`; look for one with `" + tool +
          " search <text>`.\n"
          "- Settings (C++ standard, warnings, defines, options of a library) go in `" + manifest +
          "`.\n"
          "- Do not run `cmake` directly and do not edit anything under `" + project_dir +
          "/`: " + tool + " writes it.\n"
          "- Commit `" + lockfile + "`; `" + tool + " add`, `" + tool + " remove` and `" + tool +
          " update` change it.\n"
          "- `" + tool + " help <topic>` is the reference: `" + tool + " help manifest` lists "
          "every setting.\n\n"
          "Where files go:\n\n"
          "- `src/main.cpp` is the program; `src/bin/<name>.cpp` is another program called "
          "`<name>`.\n"
          "- Every other source file under `src/` is part of the library; its public headers "
          "go in\n  `include/" + std::string(name) + "/`.\n"
          "- `tests/<name>.cpp` is a test called `<name>`: a program that passes when it "
          "returns 0.\n";
  return text;
}

} // namespace mud::cli
