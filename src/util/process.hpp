// The only way any module starts a child process.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

struct Command {
  // Absolute, or a bare name looked up on PATH. On Windows a name or path without an extension
  // is tried with .exe first.
  std::filesystem::path program;
  // Passed as-is: no shell, no quoting by the caller. On Windows the arguments of cmd.exe are
  // the exception: cmd reads its command line by rules of its own, so they are joined with
  // spaces and passed unquoted.
  std::vector<std::string> args;
  std::filesystem::path cwd;      // empty = the current directory
  // Variables set on top of the inherited environment. An empty value unsets the variable.
  // On Windows names match without regard to case, as Windows itself treats them.
  std::map<std::string, std::string> env;
  // When set, replaces the inherited environment completely (used for the captured MSVC
  // environment). `env` is still applied on top.
  std::optional<std::map<std::string, std::string>> base_env;
  // run() only: the child's stdout is sent to the parent's stderr. Used for build tools, so
  // that mud's own stdout carries nothing but the user's program.
  bool stdout_to_stderr = false;
  // capture() only: copy the child's stdout and stderr to the parent's stderr as they arrive,
  // while still capturing them separately in Captured.
  bool tee_to_stderr = false;
  // capture() only, in place of tee_to_stderr: called with each piece of the child's stdout and
  // stderr as it arrives, one call at a time, while they are still captured.
  std::function<void(std::string_view)> on_output;
  // capture() only: the child reads this process's stdin, for a build step that asks something,
  // instead of nothing.
  bool share_stdin = false;
  // capture() only, not on Windows: the child's stdout and stderr are one terminal, wide enough
  // for any line, and all it writes is in Captured::out. Ninja then says which step it starts,
  // not only which one it finished.
  bool terminal = false;
};

struct Captured {
  int exit_code = 0;
  std::string out;
  std::string err;
};

// A child started while this process holds a lock (util/filelock.hpp) ends with this process, however
// it ends, and the lock is free only then (store.md, "Locks").

// Runs with the parent's stdin, stdout and stderr. Returns the exit code.
// Fails only when the process could not be started.
//
// An interrupt (Ctrl-C) while a child runs is the child's to act on, which it gets as well: Ninja
// takes away what its steps left half-written, and a program may end in its own way. run() then
// returns as always.
// `crash`, when given, is set to what ended a child that did not end by itself, such as
// "segmentation fault", and is left alone otherwise.
Result<int> run(const Command& command, std::string* crash = nullptr);

// What an exit code of Windows says of a program that the system ended, or could not start; empty for
// one that a program ends with by itself, and for Ctrl-C.
std::string windows_crash(std::uint32_t code);

// Runs with stdout and stderr captured and stdin closed. When this process was interrupted
// meanwhile it ends here, once the child has; with `on_output` the caller first says what it has
// to and then calls end_if_interrupted().
Result<Captured> capture(const Command& command);

// While one exists no other thread starts a program. A file that will be run is written under one:
// a child begins as a copy of this process, open files included, and the copy that waits beside it
// (process.cpp, "Keeper") keeps them, while Linux runs no file that any process has open for writing
// ("Text file busy"). On Windows a child gets no handle but its own streams, and nothing waits.
class NoStarts {
public:
  NoStarts();
  ~NoStarts();
  NoStarts(const NoStarts&) = delete;
  NoStarts& operator=(const NoStarts&) = delete;
};

// Ends this process as the interrupt would have, when one came while a child ran.
void end_if_interrupted();

// Windows, and nothing elsewhere: while one exists the console is in UTF-8, as mud is itself. The
// compiler writes in the console's code page, and Ninja keeps the paths of headers as it reads
// them there: in another one it would look for files that do not exist. run() gives the user's
// program the code page that the console had.
class Utf8Console {
public:
#ifdef _WIN32
  Utf8Console();
  ~Utf8Console();
#else
  Utf8Console() {}
#endif
  Utf8Console(const Utf8Console&) = delete;
  Utf8Console& operator=(const Utf8Console&) = delete;
};

// Looks `name` up on PATH (adding .exe on Windows). Returns an absolute path. A name with a
// folder is checked, not looked up. On Windows a program is a file named .exe or .com.
std::optional<std::filesystem::path> find_program(std::string_view name);
// The same, looked up in `path_variable`, a value of PATH, instead of the environment's. On
// Windows a program of MSYS2 or Cygwin (its folder holds msys-2.0.dll or cygwin1.dll, as Git's
// usr\bin does, or the usr\bin beside its folder does, as for Git's bin\sh.exe) is passed over: it reads paths its own way, not as the Windows programs it would
// run with. The first one passed over goes to `passed_over` when that is given.
std::optional<std::filesystem::path> find_program(std::string_view name,
                                                  std::string_view path_variable,
                                                  std::filesystem::path* passed_over = nullptr);

// Whether `folder` holds programs of MSYS2 or Cygwin, as find_program above judges them: it holds
// msys-2.0.dll or cygwin1.dll, or the usr/bin beside it holds msys-2.0.dll (Git's bin, but not
// its cmd, which holds Windows programs that start the others).
bool unix_layer_folder(const std::filesystem::path& folder);

// The folders of the PATH values in `path_values`, in order, as one `;`-separated list with `/`
// separators: without empty and relative entries, those seen before (compared without regard to
// case), and those of MSYS2 or Cygwin (unix_layer_folder). Windows: the folders a project's
// find_program searches (toolchain.md, "Search restrictions").
std::string program_folders(const std::vector<std::string_view>& path_values);

// The environment mud was started with.
std::map<std::string, std::string> inherited_environment();

// The absolute path of the running program, symbolic links resolved.
Result<std::filesystem::path> current_executable();

// The command as one line, quoted for display in --verbose output. Never executed.
std::string display(const Command& command);

} // namespace mud
