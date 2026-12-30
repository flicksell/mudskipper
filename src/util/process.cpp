#include "util/process.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/log.hpp"

namespace mud {
namespace {

std::mutex start_mutex; // NoStarts

} // namespace

std::string windows_ended_by(std::uint32_t code) {
  switch (code) {
  case 0xC0000005: return "an access violation (0xC0000005)";
  case 0xC00000FD: return "a stack overflow (0xC00000FD)";
  case 0xC0000094: return "a division by zero (0xC0000094)";
  case 0xC0000374: return "a damaged heap (0xC0000374)";
  case 0xC0000409:
    return "abort(), as after an exception that nothing catches or a failed assert (0xC0000409)";
  case 0xC0000135: return "a DLL that was not found (0xC0000135)";
  case 0xC0000139: return "a DLL that lacks a function it needs (0xC0000139)";
  case 0xC000013A: return {}; // Ctrl-C
  default: break;
  }
  if (code < 0xC0000000 || code >= 0xD0000000) { // -1 and the like are the program's own
    return {};
  }
  char text[32];
  std::snprintf(text, sizeof text, "the exception 0x%08X", static_cast<unsigned>(code));
  return text;
}

NoStarts::NoStarts() { start_mutex.lock(); }
NoStarts::~NoStarts() { start_mutex.unlock(); }

} // namespace mud

#ifdef _WIN32

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <cwctype>
#include <mutex>
#include <thread>

#include <windows.h>

#include "util/win32.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

char upper(char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; }

// Windows reads environment variable names without regard to case: Path and PATH are one.
// The order is also the one CreateProcessW wants for an environment block.
struct NameLess {
  bool operator()(const std::string& a, const std::string& b) const {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](char x, char y) { return upper(x) < upper(y); });
  }
};
using Environment = std::map<std::string, std::string, NameLess>;

// The environment the child will see: the base (inherited unless replaced) with `env` on top.
Environment child_environment(const Command& command) {
  Environment result;
  if (command.base_env) {
    for (const auto& [name, value] : *command.base_env) {
      result.insert_or_assign(name, value);
    }
  } else if (wchar_t* block = GetEnvironmentStringsW()) {
    for (const wchar_t* entry = block; *entry != L'\0'; entry += std::wcslen(entry) + 1) {
      const std::wstring_view text(entry);
      // From 1: the hidden variables that hold each drive's current folder start with '='.
      const std::size_t equals = text.find(L'=', 1);
      if (equals != std::wstring_view::npos) {
        result.emplace(win32::utf8(text.substr(0, equals)), win32::utf8(text.substr(equals + 1)));
      }
    }
    FreeEnvironmentStringsW(block);
  }
  for (const auto& [name, value] : command.env) {
    if (value.empty()) {
      result.erase(name);
    } else {
      result.insert_or_assign(name, value);
    }
  }
  return result;
}

bool is_file(const fs::path& path) {
  std::error_code ignored;
  return fs::is_regular_file(path, ignored);
}

// `path` when Windows starts it as a program, that is, when it is an .exe or a .com; else
// `path` with .exe added, as Windows looks programs up. A script without an extension beside
// the program (as npm and others install) is never chosen.
std::optional<fs::path> executable(const fs::path& path) {
  std::wstring extension = path.extension().wstring();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
  if ((extension == L".exe" || extension == L".com") && is_file(path)) {
    return path;
  }
  fs::path exe = path;
  exe += ".exe";
  return is_file(exe) ? std::optional(exe) : std::nullopt;
}

std::optional<fs::path> search_path(std::string_view name, std::string_view path_variable) {
  std::size_t begin = 0;
  while (begin <= path_variable.size()) {
    std::size_t end = path_variable.find(';', begin);
    if (end == std::string_view::npos) {
      end = path_variable.size();
    }
    std::string_view folder = path_variable.substr(begin, end - begin);
    if (folder.size() >= 2 && folder.front() == '"' && folder.back() == '"') {
      folder = folder.substr(1, folder.size() - 2);
    }
    if (!folder.empty()) {
      std::error_code error;
      const fs::path candidate = fs::absolute(fs::path(folder) / fs::path(name), error);
      if (!error) {
        if (auto found = executable(candidate)) {
          return found;
        }
      }
    }
    begin = end + 1;
  }
  return std::nullopt;
}

// Appends `arg` quoted so that CommandLineToArgvW and the C runtime read it back unchanged.
void append_quoted(std::wstring& line, std::wstring_view arg) {
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
    line += arg;
    return;
  }
  line += L'"';
  std::size_t backslashes = 0;
  for (const wchar_t c : arg) {
    if (c == L'\\') {
      ++backslashes;
      continue;
    }
    // Backslashes are literal except before a quote, where each pair stands for one.
    line.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
    backslashes = 0;
    line += c;
  }
  line.append(backslashes * 2, L'\\');
  line += L'"';
}

bool is_cmd(const fs::path& program) {
  std::string name = program.filename().string();
  std::transform(name.begin(), name.end(), name.begin(), upper);
  return name == "CMD.EXE" || name == "CMD";
}

// Owns one handle.
class Handle {
public:
  Handle() = default;
  explicit Handle(HANDLE handle) : handle_(handle) {}
  Handle(Handle&& other) noexcept : handle_(std::exchange(other.handle_, nullptr)) {}
  Handle& operator=(Handle&& other) noexcept {
    std::swap(handle_, other.handle_);
    return *this;
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() { close(); }

  HANDLE get() const { return handle_; }
  bool valid() const { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }
  void close() {
    if (valid()) {
      CloseHandle(handle_);
    }
    handle_ = nullptr;
  }

private:
  HANDLE handle_ = nullptr;
};

// An inheritable handle to the NUL device: an empty stdin, or an output that goes nowhere.
Handle null_device() {
  SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
  return Handle(CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &inherit, OPEN_EXISTING, 0, nullptr));
}

// An inheritable copy of one of this process's standard handles, or NUL when it has none, as a
// process started with that stream closed does.
Handle standard_handle(DWORD which) {
  const HANDLE handle = GetStdHandle(which);
  HANDLE copy = nullptr;
  if (handle != nullptr && handle != INVALID_HANDLE_VALUE &&
      DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, 0, TRUE,
                      DUPLICATE_SAME_ACCESS)) {
    return Handle(copy);
  }
  return null_device();
}

std::string failure(const Command& command, const std::string& reason) {
  std::string message = "cannot run " + command.program.string();
  if (!command.cwd.empty()) {
    message += " in " + command.cwd.string();
  }
  return message + ": " + reason;
}

// Starts the child with the given standard handles, which must be inheritable. They are the
// only handles it inherits. With `job`, the child and all it starts are in that job object.
// Returns the process handle.
Result<Handle> spawn(const Command& command, HANDLE in, HANDLE out, HANDLE err,
                     HANDLE job = nullptr) {
  const Environment environment = child_environment(command);

  // A bare name is looked up on the PATH the child will have.
  fs::path program = command.program;
  if (!program.has_parent_path()) {
    const auto path_variable = environment.find("PATH");
    auto found = search_path(program.string(),
                             path_variable == environment.end() ? "" : path_variable->second);
    if (!found) {
      return fail("cannot run " + program.string() + ": not found on PATH");
    }
    program = std::move(*found);
  } else {
    // Resolved here, because the child starts in `cwd`.
    std::error_code error;
    program = fs::absolute(program, error);
    if (error) {
      return fail(failure(command, os_message(error)));
    }
    program = executable(program).value_or(program);
  }

  std::wstring line;
  append_quoted(line, command.program.wstring());
  // cmd.exe reads its command line by rules of its own, which no quoting serves: its
  // arguments are passed as they are.
  const bool verbatim = is_cmd(program);
  for (const std::string& arg : command.args) {
    line += L' ';
    if (verbatim) {
      line += win32::wide(arg);
    } else {
      append_quoted(line, win32::wide(arg));
    }
  }

  std::wstring block;
  for (const auto& [name, value] : environment) {
    block += win32::wide(name + "=" + value);
    block += L'\0';
  }
  block += L'\0';
  if (environment.empty()) {
    block += L'\0';
  }

  // Only the three standard handles are inherited, whatever else this process has open.
  HANDLE inherited[3] = {in};
  std::size_t count = 1;
  for (const HANDLE handle : {out, err}) {
    if (std::find(inherited, inherited + count, handle) == inherited + count) {
      inherited[count++] = handle;
    }
  }
  SIZE_T size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
  std::vector<char> storage(size);
  auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
  if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) {
    return fail(failure(command, win32::error_text(GetLastError())));
  }
  if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                 count * sizeof(HANDLE), nullptr, nullptr)) {
    const DWORD code = GetLastError();
    DeleteProcThreadAttributeList(attributes);
    return fail(failure(command, win32::error_text(code)));
  }

  STARTUPINFOEXW startup = {};
  startup.StartupInfo.cb = sizeof startup;
  startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  startup.StartupInfo.hStdInput = in;
  startup.StartupInfo.hStdOutput = out;
  startup.StartupInfo.hStdError = err;
  startup.lpAttributeList = attributes;
  const std::wstring application = program.wstring();
  const std::wstring cwd = command.cwd.wstring();
  PROCESS_INFORMATION process = {};
  const BOOL started = CreateProcessW(
      application.c_str(), line.data(), nullptr, nullptr, TRUE,
      CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT |
          (job != nullptr ? CREATE_SUSPENDED : 0), // until it is in the job
      block.data(),
      cwd.empty() ? nullptr : cwd.c_str(), &startup.StartupInfo, &process);
  const DWORD code = GetLastError();
  DeleteProcThreadAttributeList(attributes);
  if (!started) {
    return fail(failure(command, win32::error_text(code)));
  }
  if (job != nullptr) {
    // Where this is refused, an interrupt waits for the child and what it has started.
    AssignProcessToJobObject(job, process.hProcess);
    ResumeThread(process.hThread);
  }
  CloseHandle(process.hThread);
  return Handle(process.hProcess);
}

// The tools that run for capture(), each with all it has started.
struct RunningTool {
  HANDLE job = nullptr;
  DWORD process = 0;
};
std::mutex running_mutex;
std::vector<RunningTool> running_tools;

// Whether `process` is the server that every compiler on the machine writes its debug information
// through, which the first one starts: another build may be using it.
bool is_shared_server(HANDLE process) {
  std::wstring path(32768, L'\0');
  DWORD size = static_cast<DWORD>(path.size());
  if (!QueryFullProcessImageNameW(process, 0, path.data(), &size)) {
    return false;
  }
  path.resize(size);
  return CompareStringOrdinal(fs::path(path).filename().c_str(), -1, L"mspdbsrv.exe", -1, TRUE) ==
         CSTR_EQUAL;
}

// Ends what the running tools have started, and with `themselves` the tools too. False when none
// runs.
bool end_tools(bool themselves) {
  const std::lock_guard hold(running_mutex);
  for (const RunningTool& tool : running_tools) {
    constexpr DWORD most = 4096;
    std::vector<ULONG_PTR> buffer(most + sizeof(JOBOBJECT_BASIC_PROCESS_ID_LIST) / sizeof(ULONG_PTR));
    auto* list = reinterpret_cast<JOBOBJECT_BASIC_PROCESS_ID_LIST*>(buffer.data());
    if (!QueryInformationJobObject(tool.job, JobObjectBasicProcessIdList, list,
                                   static_cast<DWORD>(buffer.size() * sizeof(ULONG_PTR)), nullptr)) {
      continue;
    }
    for (DWORD i = 0; i < list->NumberOfProcessIdsInList; ++i) {
      const DWORD id = static_cast<DWORD>(list->ProcessIdList[i]);
      if (id == tool.process && !themselves) {
        continue;
      }
      const Handle process(
          OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id));
      if (process.valid() && !is_shared_server(process.get())) {
        TerminateProcess(process.get(), 0xC000013A); // STATUS_CONTROL_C_EXIT
      }
    }
  }
  return !running_tools.empty();
}

std::atomic<bool> interrupted_flag = false;

// Runs on a thread of its own, which Windows starts for each event.
BOOL WINAPI on_console_event(DWORD event) {
  if (event != CTRL_C_EVENT && event != CTRL_BREAK_EVENT) {
    return FALSE;
  }
  // The child gets it as well, and ends first: mud's own Ninja does at once, with its steps. With
  // another Ninja (that of the CI's machines) a step was seen to run to its end. What a tool has
  // started is ended after two seconds, which leaves Ninja to take away what was half made, and
  // the tool itself three seconds later. A second Ctrl-C does not wait.
  if (interrupted_flag.exchange(true)) {
    end_tools(true);
    return TRUE;
  }
  const auto ended_within = [](int milliseconds) {
    for (int waited = 0; waited < milliseconds; waited += 50) {
      {
        const std::lock_guard hold(running_mutex);
        if (running_tools.empty()) {
          return true;
        }
      }
      Sleep(50);
    }
    return false;
  };
  if (!ended_within(2000) && end_tools(false) && !ended_within(3000)) {
    end_tools(true);
  }
  return TRUE;
}

// A job object for a tool, which is among the running ones while this exists.
//
// While this process holds a lock, what it runs works on what the lock is for, and must not go on
// once the lock is gone with this process: should this one be killed, the last handle of the job is
// closed, and Windows ends what is in it. What a tool that ended by itself left running stays.
class ToolJob {
public:
  ToolJob() : job_(CreateJobObjectW(nullptr, nullptr)) {
    limit(holds_lock() ? JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE : 0);
  }
  ~ToolJob() {
    limit(0);
    const std::lock_guard hold(running_mutex);
    std::erase_if(running_tools, [&](const RunningTool& tool) { return tool.job == job_.get(); });
  }
  ToolJob(const ToolJob&) = delete;
  ToolJob& operator=(const ToolJob&) = delete;

  HANDLE get() const { return job_.get(); }
  void runs(HANDLE process) {
    if (job_.valid()) {
      const std::lock_guard hold(running_mutex);
      running_tools.push_back({job_.get(), GetProcessId(process)});
    }
  }

private:
  void limit(DWORD flags) {
    // A program that is to outlive the tool, such as the compiler's server, may leave the job.
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_BREAKAWAY_OK | flags;
    SetInformationJobObject(job_.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits);
  }

  Handle job_;
};

// While one exists an interrupt is only remembered.
struct InterruptGuard {
  InterruptGuard() { SetConsoleCtrlHandler(on_console_event, TRUE); }
  ~InterruptGuard() { SetConsoleCtrlHandler(on_console_event, FALSE); }
  InterruptGuard(const InterruptGuard&) = delete;
  InterruptGuard& operator=(const InterruptGuard&) = delete;
};

// The code pages the console had, while it is in UTF-8; else 0.
std::atomic<UINT> output_before = 0;
std::atomic<UINT> input_before = 0;
bool utf8_wanted = false; // a Utf8Console exists

void console_in_utf8() {
  // 0 without a console.
  if (const UINT now = GetConsoleOutputCP(); now != 0 && now != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) {
    output_before = now;
  }
  if (const UINT now = GetConsoleCP(); now != 0 && now != CP_UTF8 && SetConsoleCP(CP_UTF8)) {
    input_before = now;
  }
}

void console_as_it_was() {
  if (const UINT before = output_before.exchange(0); before != 0) {
    SetConsoleOutputCP(before);
  }
  if (const UINT before = input_before.exchange(0); before != 0) {
    SetConsoleCP(before);
  }
}

// An event that ends mud, which no InterruptGuard has kept from here.
BOOL WINAPI on_end(DWORD) {
  console_as_it_was();
  return FALSE;
}

Result<int> wait_for(const Handle& process, const Command& command) {
  DWORD code = 0;
  if (WaitForSingleObject(process.get(), INFINITE) != WAIT_OBJECT_0 ||
      !GetExitCodeProcess(process.get(), &code)) {
    return fail("cannot wait for " + command.program.string() + ": " +
                win32::error_text(GetLastError()));
  }
  return static_cast<int>(code);
}

// Where captured output is copied when tee_to_stderr is set. Shared by the two readers.
struct Tee {
  std::mutex mutex;
  HANDLE target = nullptr;
  bool on = false;
  const std::function<void(std::string_view)>* callback = nullptr;

  void write(const char* data, DWORD size) {
    const std::lock_guard<std::mutex> hold(mutex);
    if (callback != nullptr) {
      (*callback)(std::string_view(data, size));
      return;
    }
    while (on && size > 0) {
      DWORD written = 0;
      if (!WriteFile(target, data, size, &written, nullptr)) {
        on = false; // stderr cannot be written to; capturing goes on
      }
      data += written;
      size -= written;
    }
  }
};

// Reads `pipe` to its end into `sink`.
void drain(HANDLE pipe, std::string& sink, Tee& tee) {
  char buffer[65536];
  DWORD count = 0;
  while (ReadFile(pipe, buffer, sizeof buffer, &count, nullptr) && count > 0) {
    sink.append(buffer, count);
    tee.write(buffer, count);
  }
}

// A pipe whose write end the child inherits.
bool open_pipe(Handle& read_end, Handle& write_end) {
  SECURITY_ATTRIBUTES inherit = {sizeof inherit, nullptr, TRUE};
  HANDLE read_handle = nullptr;
  HANDLE write_handle = nullptr;
  if (!CreatePipe(&read_handle, &write_handle, &inherit, 0)) {
    return false;
  }
  read_end = Handle(read_handle);
  write_end = Handle(write_handle);
  return SetHandleInformation(read_handle, HANDLE_FLAG_INHERIT, 0) != 0;
}

} // namespace

void end_if_interrupted() {
  if (interrupted_flag) {
    say_held_warnings();
    console_as_it_was();
    ExitProcess(0xC000013A); // STATUS_CONTROL_C_EXIT
  }
}

Utf8Console::Utf8Console() {
  utf8_wanted = true;
  SetConsoleCtrlHandler(on_end, TRUE);
  console_in_utf8();
}

Utf8Console::~Utf8Console() {
  console_as_it_was();
  SetConsoleCtrlHandler(on_end, FALSE);
  utf8_wanted = false;
}

Result<int> run(const Command& command, Ended* ended) {
  // What this process has buffered comes before what the child writes.
  std::fflush(stdout);
  std::fflush(stderr);
  const InterruptGuard guard;
  const Handle in = standard_handle(STD_INPUT_HANDLE);
  const Handle out =
      standard_handle(command.stdout_to_stderr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
  const Handle err = standard_handle(STD_ERROR_HANDLE);
  console_as_it_was();
  // Not the user's own program, which runs under no lock.
  const ToolJob job;
  auto process =
      spawn(command, in.get(), out.get(), err.get(), holds_lock() ? job.get() : nullptr);
  auto code = process ? wait_for(*process, command) : std::unexpected(process.error());
  if (code && ended != nullptr) {
    ended->by = windows_ended_by(static_cast<std::uint32_t>(*code));
  }
  if (utf8_wanted) {
    console_in_utf8();
  }
  return code;
}

Result<Captured> capture(const Command& command) {
  Handle out_read;
  Handle out_write;
  Handle err_read;
  Handle err_write;
  if (!open_pipe(out_read, out_write) || !open_pipe(err_read, err_write)) {
    return fail(failure(command, "pipe: " + win32::error_text(GetLastError())));
  }
  const InterruptGuard guard;
  ToolJob job;
  const Handle in = command.share_stdin ? standard_handle(STD_INPUT_HANDLE) : null_device();
  auto process = spawn(command, in.get(), out_write.get(), err_write.get(), job.get());
  // Only the child holds the write ends now, so the reads end when it does.
  out_write.close();
  err_write.close();
  if (!process) {
    return std::unexpected(process.error());
  }
  job.runs(process->get());

  Tee tee;
  if (command.on_output) {
    tee.callback = &command.on_output;
  } else if (command.tee_to_stderr) {
    std::fflush(stderr);
    tee.target = GetStdHandle(STD_ERROR_HANDLE);
    tee.on = tee.target != nullptr && tee.target != INVALID_HANDLE_VALUE;
  }
  // Both pipes are drained together: a child that fills one while we wait on the other would
  // otherwise block for ever.
  Captured captured;
  std::thread err_reader(drain, err_read.get(), std::ref(captured.err), std::ref(tee));
  drain(out_read.get(), captured.out, tee);
  err_reader.join();

  auto exit_code = wait_for(*process, command);
  if (!exit_code) {
    return std::unexpected(exit_code.error());
  }
  captured.exit_code = *exit_code;
  if (!command.on_output) {
    end_if_interrupted();
  }
  return captured;
}

std::optional<std::filesystem::path> find_program(std::string_view name) {
  const fs::path path(name);
  if (path.has_parent_path()) {
    std::error_code error;
    const fs::path absolute = fs::absolute(path, error);
    return error ? std::nullopt : executable(absolute);
  }
  return search_path(name, get_env("PATH").value_or(""));
}

std::map<std::string, std::string> inherited_environment() {
  const Environment environment = child_environment(Command{});
  return {environment.begin(), environment.end()};
}

std::optional<std::filesystem::path> find_program(std::string_view name,
                                                  std::string_view path_variable,
                                                  std::filesystem::path* passed_over) {
  std::size_t begin = 0;
  while (begin <= path_variable.size()) {
    std::size_t end = path_variable.find(';', begin);
    if (end == std::string_view::npos) {
      end = path_variable.size();
    }
    if (auto found = search_path(name, path_variable.substr(begin, end - begin))) {
      if (!unix_layer_folder(found->parent_path())) {
        return found;
      }
      if (passed_over != nullptr && passed_over->empty()) {
        *passed_over = *found;
      }
    }
    begin = end + 1;
  }
  return std::nullopt;
}

} // namespace mud

#else

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <initializer_list>
#include <optional>

#include <fcntl.h>
#include <poll.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include <sys/ioctl.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

extern char** environ;

namespace mud {
namespace {

using Environment = std::map<std::string, std::string>;

std::string error_text(int code) { return std::generic_category().message(code); }

// The environment the child will see: the base (inherited unless replaced) with `env` on top.
Environment child_environment(const Command& command) {
  Environment result;
  if (command.base_env) {
    result = *command.base_env;
  } else {
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
      const std::string_view text(*entry);
      const std::size_t equals = text.find('=');
      if (equals != std::string_view::npos) {
        result[std::string(text.substr(0, equals))] = std::string(text.substr(equals + 1));
      }
    }
  }
  for (const auto& [name, value] : command.env) {
    if (value.empty()) {
      result.erase(name);
    } else {
      result[name] = value;
    }
  }
  return result;
}

bool is_executable_file(const std::filesystem::path& path) {
  std::error_code ignored;
  return std::filesystem::is_regular_file(path, ignored) && access(path.c_str(), X_OK) == 0;
}

std::optional<std::filesystem::path> search_path(std::string_view name,
                                                 std::string_view path_variable) {
  std::size_t begin = 0;
  while (begin <= path_variable.size()) {
    std::size_t end = path_variable.find(':', begin);
    if (end == std::string_view::npos) {
      end = path_variable.size();
    }
    const std::string_view folder = path_variable.substr(begin, end - begin);
    if (!folder.empty()) {
      std::error_code error;
      std::filesystem::path candidate =
          std::filesystem::absolute(std::filesystem::path(folder) / name, error);
      if (!error && is_executable_file(candidate)) {
        return candidate;
      }
    }
    begin = end + 1;
  }
  return std::nullopt;
}

// Opens a pipe whose ends are close-on-exec and numbered above 2. When the parent runs with a
// standard stream closed, pipe() hands out that number, and the child's own setup of its
// standard streams would then overwrite or silently keep the pipe end.
bool open_pipe(int (&ends)[2]) {
  int raw[2];
  if (pipe(raw) != 0) {
    return false;
  }
  ends[0] = fcntl(raw[0], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  ends[1] = ends[0] < 0 ? -1 : fcntl(raw[1], F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  const int code = errno;
  close(raw[0]);
  close(raw[1]);
  if (ends[1] < 0) {
    if (ends[0] >= 0) {
      close(ends[0]);
    }
    errno = code;
    return false;
  }
  return true;
}

// dup2, retried when a signal interrupts it. Async-signal-safe.
bool move_fd(int from, int to) {
  while (dup2(from, to) < 0) {
    if (errno != EINTR) {
      return false;
    }
  }
  return true;
}

// Writes all `size` bytes to `fd`, retrying short writes, signals and non-blocking backpressure.
// Returns false if the descriptor cannot be written (for example, closed or broken pipe).
bool write_all(int fd, const char* data, std::size_t size) {
  while (size > 0) {
    const ssize_t written = write(fd, data, size);
    if (written > 0) {
      data += written;
      size -= static_cast<std::size_t>(written);
    } else if (written < 0 && errno == EINTR) {
      continue;
#if EAGAIN != EWOULDBLOCK
    } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
#else
    } else if (written < 0 && errno == EAGAIN) {
#endif
      pollfd target = {fd, POLLOUT, 0};
      if (poll(&target, 1, -1) < 0 && errno != EINTR) {
        return false;
      }
    } else {
      return false;
    }
  }
  return true;
}

volatile std::sig_atomic_t interrupted_flag = 0;
volatile std::sig_atomic_t running_child = 0;
volatile std::sig_atomic_t passed_on = 0;

void on_interrupt(int, siginfo_t* info, void*) {
  interrupted_flag = 1;
  // A terminal sends the signal to the child as well; another process sent it here alone.
  if (info != nullptr && info->si_pid > 0 && running_child > 0) {
    const int code = errno;
    kill(static_cast<pid_t>(running_child), SIGINT);
    passed_on = 1;
    errno = code;
  }
}

// While one exists an interrupt is only remembered. A SIGINT that is ignored (a job in the
// background of a script) stays so.
class InterruptGuard {
public:
  InterruptGuard() {
    struct sigaction current {};
    if (sigaction(SIGINT, nullptr, &current) != 0 || current.sa_handler != SIG_DFL) {
      return;
    }
    struct sigaction action {};
    action.sa_sigaction = on_interrupt;
    action.sa_flags = SA_SIGINFO;
    sigemptyset(&action.sa_mask);
    set_ = sigaction(SIGINT, &action, &before_) == 0;
  }
  ~InterruptGuard() {
    running_child = 0;
    if (set_) {
      sigaction(SIGINT, &before_, nullptr);
    }
  }
  InterruptGuard(const InterruptGuard&) = delete;
  InterruptGuard& operator=(const InterruptGuard&) = delete;

private:
  struct sigaction before_ {};
  bool set_ = false;
};

// A terminal that passes every byte on as it is: its two ends, close-on-exec and numbered above 2.
bool open_terminal(int (&ends)[2]) {
  const int raw = posix_openpt(O_RDWR | O_NOCTTY);
  if (raw < 0) {
    return false;
  }
  ends[0] = fcntl(raw, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  close(raw);
  if (ends[0] < 0) {
    return false;
  }
  const char* name = grantpt(ends[0]) == 0 && unlockpt(ends[0]) == 0 ? ptsname(ends[0]) : nullptr;
  const int other = name == nullptr ? -1 : open(name, O_RDWR | O_NOCTTY);
  ends[1] = other < 0 ? -1 : fcntl(other, F_DUPFD_CLOEXEC, STDERR_FILENO + 1);
  if (other >= 0) {
    close(other);
  }
  termios settings{};
  winsize size{};
  size.ws_row = 50;
  size.ws_col = 4000;
  bool good = ends[1] >= 0 && tcgetattr(ends[1], &settings) == 0;
  if (good) {
    cfmakeraw(&settings);
    good = tcsetattr(ends[1], TCSANOW, &settings) == 0 && ioctl(ends[1], TIOCSWINSZ, &size) == 0;
  }
  if (!good) {
    close(ends[0]);
    if (ends[1] >= 0) {
      close(ends[1]);
    }
  }
  return good;
}

// Starts the child. With `out_fd` and `err_fd` set, they become its stdout and stderr and its
// stdin reads end-of-file; otherwise it shares the parent's three streams. With `told_fd` set, the
// child writes its number there before it becomes the program (Keeper).
Result<pid_t> spawn(const Command& command, int told_fd, int out_fd = -1, int err_fd = -1) {
  const Environment environment = child_environment(command);

  // A bare name is looked up on the PATH the child will have.
  std::filesystem::path program = command.program;
  if (program.is_relative() && program.has_parent_path()) {
    // Resolved here, because the child changes into `cwd` before it starts the program.
    std::error_code error;
    program = std::filesystem::absolute(program, error);
    if (error) {
      return fail("cannot run " + command.program.string() + ": " + os_message(error));
    }
  } else if (!program.has_parent_path()) {
    const auto path_variable = environment.find("PATH");
    auto found = search_path(program.string(),
                             path_variable == environment.end() ? "" : path_variable->second);
    if (!found) {
      return fail("cannot run " + program.string() + ": not found on PATH");
    }
    program = std::move(*found);
  }

  std::vector<std::string> env_strings;
  for (const auto& [name, value] : environment) {
    env_strings.push_back(name + "=" + value);
  }
  std::vector<char*> envp;
  for (std::string& entry : env_strings) {
    envp.push_back(entry.data());
  }
  envp.push_back(nullptr);

  std::string argv0 = command.program.string();
  std::vector<std::string> args = command.args;
  std::vector<char*> argv = {argv0.data()};
  for (std::string& arg : args) {
    argv.push_back(arg.data());
  }
  argv.push_back(nullptr);

  const std::string cwd = command.cwd.string();

  // The child reports a failure to start through this pipe. It closes by itself when the
  // program starts, so reading nothing from it means success.
  int report[2];
  if (!open_pipe(report)) {
    return fail("cannot run " + program.string() + ": pipe: " + error_text(errno));
  }

  // An interrupt that comes while the child is being started waits until the child is on record,
  // and is then passed on to it whoever sent it: the child may not have been there to get it, and
  // not every system still says who sent a signal that waited.
  sigset_t interrupt;
  sigset_t before;
  sigemptyset(&interrupt);
  sigaddset(&interrupt, SIGINT);
  const bool held = pthread_sigmask(SIG_BLOCK, &interrupt, &before) == 0;
  passed_on = 0;
  const pid_t pid = fork();
  if (pid > 0) {
    running_child = pid;
  }
  if (held && pid != 0) {
    sigset_t waiting;
    const bool came = sigpending(&waiting) == 0 && sigismember(&waiting, SIGINT) == 1;
    pthread_sigmask(SIG_SETMASK, &before, nullptr); // the handler runs here
    if (came && pid > 0 && interrupted_flag != 0 && passed_on == 0) {
      kill(pid, SIGINT);
    }
  }
  if (pid < 0) {
    const std::string reason = error_text(errno);
    close(report[0]);
    close(report[1]);
    return fail("cannot run " + program.string() + ": fork: " + reason);
  }
  if (pid == 0) {
    // In the child: only async-signal-safe calls, and no allocation, until the program starts.
    if (told_fd >= 0) {
      const pid_t self = getpid();
      (void)!write(told_fd, &self, sizeof self);
    }
    if (held) {
      // Until the program starts, an interrupt ends the child as it would end the program.
      struct sigaction current {};
      if (sigaction(SIGINT, nullptr, &current) == 0 && (current.sa_flags & SA_SIGINFO) != 0 &&
          current.sa_sigaction == on_interrupt) {
        signal(SIGINT, SIG_DFL);
      }
      pthread_sigmask(SIG_SETMASK, &before, nullptr);
    }
    bool ready = true;
    if (out_fd >= 0) {
      const bool shared = command.share_stdin && fcntl(STDIN_FILENO, F_GETFD) >= 0;
      const int null_fd = shared ? STDIN_FILENO : open("/dev/null", O_RDONLY);
      ready = null_fd >= 0 && move_fd(null_fd, STDIN_FILENO) &&
              move_fd(out_fd, STDOUT_FILENO) && move_fd(err_fd, STDERR_FILENO);
      // Opened as 1 or 2 when the parent has those closed; then already replaced above.
      if (null_fd > STDERR_FILENO) {
        close(null_fd);
      }
    } else if (command.stdout_to_stderr) {
      ready = move_fd(STDERR_FILENO, STDOUT_FILENO);
    }
    if (ready && !cwd.empty()) {
      ready = chdir(cwd.c_str()) == 0;
    }
    if (ready) {
      execve(program.c_str(), argv.data(), envp.data());
    }
    const int code = errno;
    (void)!write(report[1], &code, sizeof code);
    _exit(127);
  }

  close(report[1]);
  int code = 0;
  ssize_t count = 0;
  do {
    count = read(report[0], &code, sizeof code);
  } while (count < 0 && errno == EINTR);
  close(report[0]);
  if (count > 0) {
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    std::string message = "cannot run " + program.string();
    if (!cwd.empty()) {
      message += " in " + cwd;
    }
    const bool disk = code == EACCES && lets_no_program_run(program.parent_path());
    return fail(message + ": " + error_text(code),
                disk ? "no program may run on that disk, which is mounted with `noexec`: use a folder "
                       "on another"
                     : "");
  }
  return pid;
}

// While this process holds a lock, what it runs works on what the lock is for. Should this process
// be killed, the lock would be free at once, and the program would go on: a Ninja of the last build
// would write its outputs over those of the next. So a copy of this process waits beside the child.
// It has the locks too, since a lock belongs to the open file they share. When it finds this process
// gone it ends the child, waits until it is gone, and ends, and only then the locks are free.
//
// The copy is made before the child, and the child itself tells it its number before it becomes the
// program: at whatever instant this process is killed, no program runs that the copy does not know.
//
// The child itself does not get the locks: what it leaves running (a compiler cache's server) would
// hold them for ever.
class Keeper {
public:
  // `ends`: those of the pipes from the child to this process. The copy closes its own, so that each
  // side is told when the other is gone instead of waiting for it.
  explicit Keeper(std::initializer_list<int> ends = {}) {
    if (!holds_lock() || !open_pipe(told_)) {
      return;
    }
    const pid_t parent = getpid();
    pid_ = fork();
    if (pid_ == 0) {
      for (const int fd : ends) {
        close(fd); // -1 is no error to mind
      }
      close(told_[1]);
      keep(parent, told_[0]);
    }
  }
  ~Keeper() {
    started();
    end();
  }
  Keeper(const Keeper&) = delete;
  Keeper& operator=(const Keeper&) = delete;

  // Where the child writes its number; -1 when nobody asks.
  int told_fd() const { return pid_ > 0 ? told_[1] : -1; }

  // For when the child was started, or could not be: nobody else will write its number.
  void started() {
    for (int& fd : told_) {
      if (fd >= 0) {
        close(fd);
      }
      fd = -1;
    }
  }

  // For when the child has ended.
  void end() {
    if (pid_ > 0) {
      kill(pid_, SIGKILL);
      while (waitpid(pid_, nullptr, 0) < 0 && errno == EINTR) {
      }
      pid_ = -1;
    }
  }

private:
  // Only async-signal-safe calls: another thread may have held any lock of the C library.
  [[noreturn]] static void keep(pid_t parent, int told) {
    // An interrupt, or the end of the terminal, is for the others to act on.
    sigset_t all;
    sigfillset(&all);
    sigprocmask(SIG_BLOCK, &all, nullptr);
    setpgid(0, 0);
    // Nobody who reads what this process writes waits for the copy.
    for (const int fd : {STDIN_FILENO, STDOUT_FILENO, STDERR_FILENO}) {
      close(fd);
    }
    pid_t child = 0;
    ssize_t count = 0;
    do {
      count = read(told, &child, sizeof child);
    } while (count < 0 && errno == EINTR);
    if (count != sizeof child) {
      _exit(0); // this process ended, or gave up, before there was a child
    }
    // Names the child also once its number could be another's, and says when it has ended where
    // nobody asks for its exit code (a container whose first process does not).
    int handle = -1;
#if defined(__linux__) && defined(SYS_pidfd_open)
    handle = static_cast<int>(syscall(SYS_pidfd_open, child, 0));
#endif
    while (getppid() == parent) {
      poll(nullptr, 0, 50);
    }
    kill(child, SIGTERM); // Ninja takes away what its steps left half-written
    if (handle >= 0) {
      pollfd ended = {handle, POLLIN, 0};
      while (poll(&ended, 1, -1) < 0 && errno == EINTR) {
      }
      _exit(0);
    }
#ifdef __linux__
    int left = 1000; // 10 s: without a handle, one that has ended may never seem to
#else
    int left = -1;
#endif
    while (left-- != 0 && kill(child, 0) == 0) {
      poll(nullptr, 0, 10);
    }
    _exit(0);
  }

  pid_t pid_ = -1;
  int told_[2] = {-1, -1};
};

std::string fault_name(int signal) {
  switch (signal) {
  case SIGSEGV: return "SIGSEGV (segmentation fault)";
  case SIGBUS: return "SIGBUS (bus error)";
  case SIGABRT: return "SIGABRT (abort)";
  case SIGFPE: return "SIGFPE (arithmetic error)";
  case SIGILL: return "SIGILL (illegal instruction)";
  case SIGTRAP: return "SIGTRAP (trap)";
  case SIGKILL: return "SIGKILL (killed)";
  default: return {};
  }
}

Result<int> wait_for(pid_t pid, const Command& command, Ended* ended = nullptr) {
  int status = 0;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      return fail("cannot wait for " + command.program.string() + ": " + error_text(errno));
    }
  }
  if (WIFSIGNALED(status)) {
    if (ended != nullptr) {
      ended->by = fault_name(WTERMSIG(status));
    }
    return 128 + WTERMSIG(status);
  }
  return WEXITSTATUS(status);
}

} // namespace

void end_if_interrupted() {
  if (interrupted_flag == 0) {
    return;
  }
  say_held_warnings();
  std::fflush(stdout);
  signal(SIGINT, SIG_DFL);
  raise(SIGINT);
}

Result<int> run(const Command& command, Ended* ended) {
  const InterruptGuard guard;
  std::unique_lock starting(start_mutex);
  Keeper keeper;
  auto pid = spawn(command, keeper.told_fd());
  keeper.started();
  starting.unlock();
  if (!pid) {
    return std::unexpected(pid.error());
  }
  return wait_for(*pid, command, ended);
}

Result<Captured> capture(const Command& command) {
  const InterruptGuard guard;
  // Until the ends the child writes to are closed here: a copy of them in what another thread
  // starts would keep this one waiting for the end of that program too.
  std::unique_lock starting(start_mutex);
  int out_pipe[2];
  int err_pipe[2] = {-1, -1};
  const bool terminal = command.terminal && open_terminal(out_pipe);
  if (!terminal && !open_pipe(out_pipe)) {
    return fail("cannot run " + command.program.string() + ": pipe: " + error_text(errno));
  }
  if (!terminal && !open_pipe(err_pipe)) {
    const std::string reason = error_text(errno);
    close(out_pipe[0]);
    close(out_pipe[1]);
    return fail("cannot run " + command.program.string() + ": pipe: " + reason);
  }
  // Close-on-exec: only the copies made onto the child's stdout and stderr survive into it.
  Keeper keeper({out_pipe[0], out_pipe[1], err_pipe[0], err_pipe[1]});
  auto pid = spawn(command, keeper.told_fd(), out_pipe[1], terminal ? out_pipe[1] : err_pipe[1]);
  keeper.started();
  close(out_pipe[1]);
  if (!terminal) {
    close(err_pipe[1]);
  }
  starting.unlock();
  if (!pid) {
    close(out_pipe[0]);
    if (!terminal) {
      close(err_pipe[0]);
    }
    return std::unexpected(pid.error());
  }

  // Both pipes are drained together: a child that fills one while we wait on the other would
  // otherwise block for ever.
  Captured captured;
  if (command.tee_to_stderr) {
    std::fflush(stderr);
  }
  bool tee = command.tee_to_stderr;
  pollfd streams[2] = {{out_pipe[0], POLLIN, 0}, {err_pipe[0], POLLIN, 0}};
  std::string* const sinks[2] = {&captured.out, &captured.err};
  int open_streams = terminal ? 1 : 2;
  char buffer[65536];
  while (open_streams > 0) {
    if (poll(streams, 2, -1) < 0) {
      if (errno == EINTR) {
        continue;
      }
      break;
    }
    for (int i = 0; i < 2; ++i) {
      if (streams[i].fd < 0 || streams[i].revents == 0) {
        continue;
      }
      const ssize_t count = read(streams[i].fd, buffer, sizeof buffer);
      if (count > 0) {
        sinks[i]->append(buffer, static_cast<std::size_t>(count));
        if (command.on_output) {
          command.on_output(std::string_view(buffer, static_cast<std::size_t>(count)));
        } else if (tee && !write_all(STDERR_FILENO, buffer, static_cast<std::size_t>(count))) {
          tee = false;
        }
      } else if (count == 0 || errno != EINTR) {
        close(streams[i].fd);
        streams[i].fd = -1; // poll ignores negative descriptors
        --open_streams;
      }
    }
  }
  for (const pollfd& stream : streams) {
    if (stream.fd >= 0) {
      close(stream.fd);
    }
  }

  auto exit_code = wait_for(*pid, command);
  keeper.end();
  if (!exit_code) {
    return std::unexpected(exit_code.error());
  }
  captured.exit_code = *exit_code;
  if (!command.on_output) {
    end_if_interrupted();
  }
  return captured;
}

std::optional<std::filesystem::path> find_program(std::string_view name) {
  const std::filesystem::path path(name);
  if (path.has_parent_path()) {
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(path, error);
    return !error && is_executable_file(absolute) ? std::optional(absolute) : std::nullopt;
  }
  return search_path(name, get_env("PATH").value_or(""));
}

std::map<std::string, std::string> inherited_environment() {
  return child_environment(Command{});
}

std::optional<std::filesystem::path> find_program(std::string_view name,
                                                  std::string_view path_variable,
                                                  std::filesystem::path* /*passed_over*/) {
  return search_path(name, path_variable);
}

} // namespace mud

#endif // _WIN32

namespace mud {

bool unix_layer_folder(const std::filesystem::path& folder) {
  // Git for Windows' bin\sh.exe and bin\bash.exe start the MSYS ones in usr\bin beside it. Its
  // cmd, the folder its installer puts on PATH, holds Windows programs only.
  std::error_code error;
  std::string name = folder.filename().string();
  std::ranges::transform(name, name.begin(),
                         [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return std::filesystem::exists(folder / "msys-2.0.dll", error) ||
         std::filesystem::exists(folder / "cygwin1.dll", error) ||
         (name != "cmd" &&
          std::filesystem::exists(folder.parent_path() / "usr" / "bin" / "msys-2.0.dll", error));
}

std::string program_folders(const std::vector<std::string_view>& path_values) {
  std::string out;
  std::set<std::string> seen;
  for (std::string_view value : path_values) {
    while (!value.empty()) {
      const std::size_t end = std::min(value.find(';'), value.size());
      std::string folder(value.substr(0, end));
      value.remove_prefix(std::min(end + 1, value.size()));
      std::replace(folder.begin(), folder.end(), '\\', '/');
      while (folder.size() > 1 && folder.ends_with('/') && !folder.ends_with(":/")) {
        folder.pop_back();
      }
      std::string key = folder;
      std::ranges::transform(key, key.begin(),
                             [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
      if (folder.empty() || !std::filesystem::path(folder).is_absolute() || !seen.insert(key).second ||
          unix_layer_folder(folder)) {
        continue;
      }
      out += (out.empty() ? "" : ";") + folder;
    }
  }
  return out;
}

std::string display(const Command& command) {
  // Words made only of these characters are shown bare; anything else is single-quoted.
  constexpr std::string_view plain =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_@%+=:,./-";
  const auto quoted = [&](const std::string& word) {
    if (!word.empty() && word.find_first_not_of(plain) == std::string::npos) {
      return word;
    }
    std::string result = "'";
    for (const char c : word) {
      if (c == '\'') {
        result += "'\\''";
      } else {
        result += c;
      }
    }
    return result + "'";
  };

  std::string line = quoted(command.program.string());
  for (const std::string& arg : command.args) {
    line += ' ' + quoted(arg);
  }
  return line;
}

Result<std::filesystem::path> current_executable() {
  std::error_code error;
#ifdef _WIN32
  std::wstring buffer(260, L'\0');
  for (;;) {
    const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0) {
      return fail("cannot find the path of the running program");
    }
    if (length < buffer.size()) {
      buffer.resize(length);
      break;
    }
    buffer.resize(buffer.size() * 2);
  }
  std::filesystem::path path = std::filesystem::canonical(std::filesystem::path(buffer), error);
#elif defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string buffer(size, '\0');
  if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
    return fail("cannot find the path of the running program");
  }
  buffer.resize(buffer.find('\0'));
  std::filesystem::path path = std::filesystem::canonical(buffer, error);
#else
  std::filesystem::path path = std::filesystem::canonical("/proc/self/exe", error);
#endif
  if (error) {
    return fail("cannot find the path of the running program: " + error.message());
  }
  return path;
}

} // namespace mud
