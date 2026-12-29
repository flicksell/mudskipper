#include "util/filelock.hpp"

#include <atomic>
#include <string>
#include <system_error>
#include <utility>

#include "util/fs.hpp"

#ifdef _WIN32
#include <windows.h>

#include "util/win32.hpp"
#else
#include <cerrno>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace mud {
namespace {

std::atomic<int> locks_held = 0;

// What taking a lock came to.
enum class Taken { yes, busy, failed };

Result<void> create_parent(const std::filesystem::path& path) {
  if (path.has_parent_path()) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      return fail("cannot create the folder of lock file " + path.string() + ": " +
                  os_message(error));
    }
  }
  return {};
}

#ifdef _WIN32

// Opens the lock file, creating it and its parent folders. The handle is not inheritable: a
// lock belongs to the handle, so a child that inherited it would keep the lock held after this
// process is gone.
Result<std::intptr_t> open_lock_file(const std::filesystem::path& path) {
  if (auto created = create_parent(path); !created) {
    return std::unexpected(created.error());
  }
  const auto open = [&] {
    return CreateFileW(path.wstring().c_str(), GENERIC_READ | GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
  };
  HANDLE handle = open();
  // Another mud shares it; a program that does not is waited for, and named.
  if (handle == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION) {
    if (auto free = check_not_held(path); !free) {
      return std::unexpected(free.error());
    }
    handle = open();
  }
  if (handle == INVALID_HANDLE_VALUE) {
    return fail("cannot open lock file " + path.string() + ": " +
                win32::error_text(GetLastError()));
  }
  return reinterpret_cast<std::intptr_t>(handle);
}

HANDLE as_handle(std::intptr_t handle) { return reinterpret_cast<HANDLE>(handle); }

// The byte that is locked. Windows locks are mandatory: a locked byte cannot be read through
// another handle. This one is far past the end of any lock file, which stays readable.
constexpr DWORD lock_offset = 0x7fffffff;

// Locks the byte at lock_offset. Windows drops the lock when the handle is closed or the
// process ends.
Taken lock_handle(std::intptr_t handle, bool wait, std::string& reason) {
  OVERLAPPED at = {};
  at.Offset = lock_offset;
  const DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | (wait ? 0 : LOCKFILE_FAIL_IMMEDIATELY);
  if (LockFileEx(as_handle(handle), flags, 0, 1, 0, &at)) {
    return Taken::yes;
  }
  const DWORD code = GetLastError();
  if (!wait && code == ERROR_LOCK_VIOLATION) {
    return Taken::busy;
  }
  reason = win32::error_text(code);
  return Taken::failed;
}

void close_handle(std::intptr_t handle) { CloseHandle(as_handle(handle)); }

void unlock_handle(std::intptr_t handle) {
  OVERLAPPED at = {};
  at.Offset = lock_offset;
  UnlockFileEx(as_handle(handle), 0, 1, 0, &at);
}

#else

std::string error_text(int code) { return std::generic_category().message(code); }

// Opens the lock file, creating it and its parent folders. The descriptor is close-on-exec: a
// lock belongs to the open file, so a child that inherited the descriptor would keep the lock
// held after this process is gone.
Result<std::intptr_t> open_lock_file(const std::filesystem::path& path) {
  if (auto created = create_parent(path); !created) {
    return std::unexpected(created.error());
  }
  int fd = -1;
  do {
    fd = open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0666);
  } while (fd < 0 && errno == EINTR);
  if (fd < 0) {
    return fail("cannot open lock file " + path.string() + ": " + error_text(errno));
  }
  return fd;
}

// flock, started again when a signal interrupts it.
Taken lock_handle(std::intptr_t handle, bool wait, std::string& reason) {
  const int operation = wait ? LOCK_EX : LOCK_EX | LOCK_NB;
  while (flock(static_cast<int>(handle), operation) != 0) {
    if (errno == EINTR) {
      continue;
    }
    if (!wait && errno == EWOULDBLOCK) {
      return Taken::busy;
    }
    reason = error_text(errno);
    return Taken::failed;
  }
  return Taken::yes;
}

void close_handle(std::intptr_t handle) { close(static_cast<int>(handle)); }

// Unlocked explicitly: closing alone would leave the lock held for as long as a child that was
// forked and has not yet called exec still has its copy of the descriptor.
void unlock_handle(std::intptr_t handle) { flock(static_cast<int>(handle), LOCK_UN); }

#endif

} // namespace

FileLock::FileLock(FileLock&& other) noexcept : handle_(std::exchange(other.handle_, -1)) {}

FileLock& FileLock::operator=(FileLock&& other) noexcept {
  if (this != &other) {
    release();
    handle_ = std::exchange(other.handle_, -1);
  }
  return *this;
}

FileLock::~FileLock() { release(); }

bool holds_lock() { return locks_held > 0; }

bool FileLock::held() const { return handle_ != -1; }

void FileLock::release() {
  if (handle_ == -1) {
    return;
  }
  unlock_handle(handle_);
  close_handle(handle_);
  handle_ = -1;
  --locks_held;
}

Result<std::optional<FileLock>> try_lock_file(const std::filesystem::path& path) {
  const Result<std::intptr_t> handle = open_lock_file(path);
  if (!handle) {
    return std::unexpected(handle.error());
  }
  std::string reason;
  switch (lock_handle(*handle, false, reason)) {
  case Taken::yes:
    break;
  case Taken::busy:
    close_handle(*handle);
    return std::nullopt;
  case Taken::failed:
    close_handle(*handle);
    return fail("cannot lock " + path.string() + ": " + reason);
  }
  FileLock lock;
  lock.handle_ = *handle;
  ++locks_held;
  return lock;
}

Result<FileLock> lock_file(const std::filesystem::path& path,
                           const std::function<void()>& on_wait) {
  bool waited = false;
  for (;;) {
    Result<std::optional<FileLock>> taken = try_lock_file(path);
    if (!taken) {
      return std::unexpected(taken.error());
    }
    if (taken->has_value()) {
      return std::move(**taken);
    }
    if (!waited && on_wait) {
      on_wait();
    }
    waited = true;

    // Sleep until the holder lets go, on a handle of our own, then try again. Only
    // try_lock_file can make a FileLock, so the lock taken here cannot be kept: it is given
    // up, and another waiter may win the next attempt, which sends this one round again.
    const Result<std::intptr_t> handle = open_lock_file(path);
    if (!handle) {
      return std::unexpected(handle.error());
    }
    std::string reason;
    const Taken result = lock_handle(*handle, true, reason);
    if (result == Taken::yes) {
      // Explicitly: Windows may take a moment to drop the lock of a handle that is only closed.
      unlock_handle(*handle);
    }
    close_handle(*handle);
    if (result != Taken::yes) {
      return fail("cannot lock " + path.string() + ": " + reason);
    }
  }
}

} // namespace mud
