// Argument parsing, command dispatch and all user-facing text. Rules: docs/contracts/cli.md.
#pragma once

namespace mud {

// Returns the process exit code.
int run_cli(int argc, char** argv);

} // namespace mud
