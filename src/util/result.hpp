// Error type shared by every module. See docs/contracts/README.md, "Code rules".
#pragma once
#include <expected>
#include <string>
#include <utility>

namespace mud {

// Exit codes, per docs/contracts/cli.md.
inline constexpr int exit_failure = 1; // a build, test or operation failed
inline constexpr int exit_usage = 2;   // bad usage or an invalid manifest

struct Error {
  std::string message; // one line, lower-case start, no trailing full stop
  std::string help;    // optional: what the user should do
  int exit_code = exit_failure;
};

template <class T>
using Result = std::expected<T, Error>;

// `return fail("no compiler found", "xcode-select --install");`
inline std::unexpected<Error> fail(std::string message, std::string help = {},
                                   int exit_code = exit_failure) {
  return std::unexpected(Error{std::move(message), std::move(help), exit_code});
}

} // namespace mud
