#ifdef _WIN32
#error "Windows support for util/filelock arrives in milestone 2"
#endif

#include "util/filelock.hpp"

#include <cerrno>
#include <string>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

namespace mud {
namespace {

std::string error_text(int code) { return std::generic_category().message(code); }

// Opens the lock file, creating it and its parent folders. The descriptor is close-on-exec: a
// lock belongs to the open file, so a child that inherited the descriptor would keep the lock
// held after this process is gone.
Result<int> open_lock_file(const std::filesystem::path& path) {
  if (path.has_parent_path()) {
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);
    if (error) {
      return fail("cannot create the folder of lock file " + path.string() + ": " +
                  error.message());
    }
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

// flock, started again when a signal interrupts it. Returns 0 or an errno value.
int lock_descriptor(int fd, int operation) {
  while (flock(fd, operation) != 0) {
    if (errno != EINTR) {
      return errno;
    }
  }
  return 0;
}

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

bool FileLock::held() const { return handle_ >= 0; }

void FileLock::release() {
  if (handle_ < 0) {
    return;
  }
  const int fd = static_cast<int>(handle_);
  // Unlocked explicitly: closing alone would leave the lock held for as long as a child that
  // was forked and has not yet called exec still has its copy of the descriptor.
  flock(fd, LOCK_UN);
  close(fd);
  handle_ = -1;
}

Result<std::optional<FileLock>> try_lock_file(const std::filesystem::path& path) {
  const Result<int> fd = open_lock_file(path);
  if (!fd) {
    return std::unexpected(fd.error());
  }
  const int error = lock_descriptor(*fd, LOCK_EX | LOCK_NB);
  if (error == EWOULDBLOCK) {
    close(*fd);
    return std::nullopt;
  }
  if (error != 0) {
    close(*fd);
    return fail("cannot lock " + path.string() + ": " + error_text(error));
  }
  FileLock lock;
  lock.handle_ = *fd;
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

    // Sleep until the holder lets go, on a descriptor of our own, then try again. Only
    // try_lock_file can make a FileLock, so the lock taken here cannot be kept: it is given
    // up, and another waiter may win the next attempt, which sends this one round again.
    const Result<int> fd = open_lock_file(path);
    if (!fd) {
      return std::unexpected(fd.error());
    }
    const int error = lock_descriptor(*fd, LOCK_EX);
    close(*fd);
    if (error != 0) {
      return fail("cannot lock " + path.string() + ": " + error_text(error));
    }
  }
}

} // namespace mud
