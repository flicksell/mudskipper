// A lock between mud processes, held on a file. See docs/contracts/store.md, "Locks".
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>

#include "util/result.hpp"

namespace mud {

// Holds one exclusive lock for as long as it lives. Movable, not copyable.
//
// The lock belongs to the process, not to the file's contents: the operating system drops it
// when the process ends, however it ends, so a crash never leaves a lock behind. The file
// itself is never deleted, because deleting it would let two processes lock two different
// files of the same name.
class FileLock {
public:
  FileLock() = default; // holds nothing
  FileLock(FileLock&& other) noexcept;
  FileLock& operator=(FileLock&& other) noexcept;
  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;
  ~FileLock(); // releases

  bool held() const;
  void release(); // no effect when nothing is held

private:
  friend Result<std::optional<FileLock>> try_lock_file(const std::filesystem::path& path);
  std::intptr_t handle_ = -1; // a file descriptor, or a HANDLE on Windows
};

// Takes the lock at once, or returns nullopt when another process holds it. Creates the file
// and its parent folders. Fails only when the file cannot be created or opened.
Result<std::optional<FileLock>> try_lock_file(const std::filesystem::path& path);

// Takes the lock, waiting for as long as another process holds it. When it has to wait,
// `on_wait` is called once, before waiting, so the caller can print a status line.
//
// Not re-entrant: a process that locks a path it already holds waits for itself for ever.
Result<FileLock> lock_file(const std::filesystem::path& path,
                           const std::function<void()>& on_wait = {});

} // namespace mud
