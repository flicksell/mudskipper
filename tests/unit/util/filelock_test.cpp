#include "doctest/doctest.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <utility>

#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "test_support.hpp"
#include "util/filelock.hpp"

namespace {

// A test that waits for a lock hangs when the lock is broken. This ends the test binary
// instead, long after any working run has finished.
struct Watchdog {
  Watchdog() { alarm(120); }
  ~Watchdog() { alarm(0); }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;
};

// One direction of talk between a test and a process it forks.
struct Pipe {
  int read_end = -1;
  int write_end = -1;

  Pipe() {
    int ends[2] = {-1, -1};
    if (pipe(ends) == 0) {
      read_end = ends[0];
      write_end = ends[1];
    }
  }
  ~Pipe() {
    close(read_end);
    close(write_end);
  }
  Pipe(const Pipe&) = delete;
  Pipe& operator=(const Pipe&) = delete;

  void send(char byte) const { (void)!write(write_end, &byte, 1); }

  // True when nothing arrives for that long.
  bool silent_for(int milliseconds) const {
    pollfd waiting = {read_end, POLLIN, 0};
    return poll(&waiting, 1, milliseconds) == 0;
  }

  // The next byte, or 0 when none comes: a process that never answers fails the test.
  char receive() const {
    char byte = 0;
    if (silent_for(60000) || read(read_end, &byte, 1) != 1) {
      return 0;
    }
    return byte;
  }

  std::string receive_line() const {
    std::string line;
    for (char byte = receive(); byte != 0 && byte != '\n'; byte = receive()) {
      line.push_back(byte);
    }
    return line;
  }
};

// A forked copy of the test binary that runs `body` and exits without going back into the
// test framework. Killed at scope exit if it is still there.
class Child {
public:
  template <class Body> explicit Child(Body&& body) {
    std::fflush(nullptr);
    pid_ = fork();
    if (pid_ == 0) {
      body();
      _exit(0);
    }
  }
  ~Child() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      wait();
    }
  }
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  pid_t pid() const { return pid_; }

  // Waits for it to end. True when it exited with 0.
  bool wait() {
    int status = -1;
    while (waitpid(pid_, &status, 0) < 0 && errno == EINTR) {
    }
    pid_ = -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
  }

private:
  pid_t pid_ = -1;
};

// Kills a process the test did not fork itself.
struct KillAtExit {
  pid_t pid = -1;
  ~KillAtExit() {
    if (pid > 0) {
      kill(pid, SIGKILL);
    }
  }
};

void pause_for_ever() {
  for (;;) {
    pause();
  }
}

// True when the lock on `file` can be taken right now.
bool is_free(const std::filesystem::path& file) {
  const auto lock = mud::try_lock_file(file);
  REQUIRE(lock.has_value());
  return lock->has_value();
}

} // namespace

TEST_CASE("a lock that was never taken holds nothing") {
  mud::FileLock lock;
  CHECK_FALSE(lock.held());
  lock.release(); // no effect
  CHECK_FALSE(lock.held());
}

TEST_CASE("try_lock_file creates the file and its folders, and the file stays") {
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "locks" / "deep" / "zlib-0123456789abcdef.lock";
  {
    auto lock = mud::try_lock_file(file);
    REQUIRE(lock.has_value());
    REQUIRE(lock->has_value());
    CHECK((*lock)->held());
    CHECK(std::filesystem::is_regular_file(file));
  }
  CHECK(std::filesystem::is_regular_file(file)); // released, never deleted

  // A file that is already there is locked as it is.
  test::put(file, "kept");
  auto again = mud::try_lock_file(file);
  REQUIRE(again.has_value());
  CHECK(again->has_value());
  CHECK(test::get(file) == "kept");
}

TEST_CASE("try_lock_file returns nothing while the lock is held, and the lock again after") {
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "a.lock";
  auto first = mud::try_lock_file(file);
  REQUIRE(first.has_value());
  REQUIRE(first->has_value());

  // Not re-entrant: the holder itself is refused too.
  CHECK_FALSE(is_free(file));
  CHECK((*first)->held()); // a refused attempt takes nothing from the holder
  CHECK_FALSE(is_free(file));

  (*first)->release();
  CHECK_FALSE((*first)->held());
  CHECK(is_free(file));
  (*first)->release(); // no effect
  CHECK_FALSE((*first)->held());
}

TEST_CASE("the destructor releases") {
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "a.lock";
  {
    auto lock = mud::lock_file(file);
    REQUIRE(lock.has_value());
    CHECK(lock->held());
    CHECK_FALSE(is_free(file));
  }
  CHECK(is_free(file));
}

TEST_CASE("moving a lock hands it over") {
  test::TempDir temp;
  const std::filesystem::path first_file = temp.path / "first.lock";
  const std::filesystem::path second_file = temp.path / "second.lock";

  auto first = mud::lock_file(first_file);
  REQUIRE(first.has_value());
  mud::FileLock moved(std::move(*first));
  CHECK(moved.held());
  CHECK_FALSE(first->held());
  CHECK_FALSE(is_free(first_file));
  first->release(); // what was moved from releases nothing
  CHECK_FALSE(is_free(first_file));

  // Assigning over a lock releases the one that was held and takes the other.
  auto second = mud::lock_file(second_file);
  REQUIRE(second.has_value());
  *second = std::move(moved);
  CHECK(second->held());
  CHECK_FALSE(moved.held());
  CHECK(is_free(second_file));
  CHECK_FALSE(is_free(first_file));

  // Assigning a lock that holds nothing releases.
  *second = mud::FileLock();
  CHECK_FALSE(second->held());
  CHECK(is_free(first_file));
}

TEST_CASE("a lock file that cannot be created or opened is an error") {
  test::TempDir temp;
  test::put(temp.path / "file", "");
  std::filesystem::create_directory(temp.path / "folder");

  for (const std::filesystem::path& path :
       {temp.path / "file" / "below-a-file.lock", temp.path / "folder"}) {
    CAPTURE(path);
    const auto tried = mud::try_lock_file(path);
    REQUIRE_FALSE(tried.has_value());
    CHECK(tried.error().message.find(path.string()) != std::string::npos);
    CHECK(tried.error().exit_code == mud::exit_failure);

    bool waited = false;
    const auto locked = mud::lock_file(path, [&] { waited = true; });
    REQUIRE_FALSE(locked.has_value());
    CHECK(locked.error().message == tried.error().message);
    CHECK_FALSE(waited);
  }
}

TEST_CASE("lock_file takes a free lock at once, without calling on_wait") {
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "project" / ".mud" / "lock";
  bool waited = false;
  auto lock = mud::lock_file(file, [&] { waited = true; });
  REQUIRE(lock.has_value());
  CHECK(lock->held());
  CHECK_FALSE(waited);
  CHECK_FALSE(is_free(file));
}

TEST_CASE("a second process waits for the lock and gets it when the first lets go") {
  Watchdog watchdog;
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "a.lock";
  Pipe to_test;
  Pipe to_child;

  auto held = mud::lock_file(file);
  REQUIRE(held.has_value());

  Child child([&] {
    int waits = 0;
    const auto lock = mud::lock_file(file, [&] {
      ++waits;
      to_test.send('w');
    });
    to_test.send(lock.has_value() && lock->held() && waits == 1 ? 'l' : '!');
    to_child.receive(); // keeps the lock until the test has looked
  });

  CHECK(to_test.receive() == 'w'); // it found the lock taken and said so, once
  // It must still be waiting. This can only fail when the lock does not hold: a slow machine
  // makes the silence longer, never shorter.
  CHECK(to_test.silent_for(200));
  CHECK(held->held());

  held->release();
  CHECK(to_test.receive() == 'l'); // now it has it
  CHECK_FALSE(is_free(file));

  to_child.send('x');
  CHECK(child.wait());
  CHECK(is_free(file));
}

TEST_CASE("a holder that is killed releases the lock") {
  Watchdog watchdog;
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "a.lock";
  Pipe to_test;

  Child holder([&] {
    const auto lock = mud::lock_file(file);
    to_test.send(lock.has_value() ? 'l' : '!');
    pause_for_ever();
  });
  REQUIRE(to_test.receive() == 'l');
  CHECK_FALSE(is_free(file));

  // The holder is killed only once this process has found the lock taken and is about to
  // wait for it: the lock it then gets is the one the dead process held.
  int waits = 0;
  auto lock = mud::lock_file(file, [&] {
    ++waits;
    kill(holder.pid(), SIGKILL);
  });
  REQUIRE(lock.has_value());
  CHECK(lock->held());
  CHECK(waits == 1);
}

TEST_CASE("a program the holder started does not keep the lock when the holder is killed") {
  Watchdog watchdog;
  test::TempDir temp;
  const std::filesystem::path file = temp.path / "a.lock";
  Pipe to_test;

  // The holder takes the lock and starts a program that outlives it, as mud starts a build
  // tool: a shell that prints its process id and then becomes `sleep`.
  Child holder([&] {
    const auto lock = mud::lock_file(file);
    if (!lock.has_value()) {
      _exit(1);
    }
    if (fork() == 0) {
      dup2(to_test.write_end, STDOUT_FILENO);
      execl("/bin/sh", "sh", "-c", "echo $$; exec sleep 60", static_cast<char*>(nullptr));
      _exit(127);
    }
    pause_for_ever();
  });
  KillAtExit program{static_cast<pid_t>(std::atol(to_test.receive_line().c_str()))};
  REQUIRE(program.pid > 0);
  CHECK_FALSE(is_free(file));

  kill(holder.pid(), SIGKILL);
  holder.wait();
  REQUIRE(kill(program.pid, 0) == 0); // the program is still running

  // Had the program inherited the lock, this would wait for it; then the wait ends the
  // program, so that a broken lock fails the test instead of stalling it.
  int waits = 0;
  auto lock = mud::lock_file(file, [&] {
    ++waits;
    kill(program.pid, SIGKILL);
  });
  REQUIRE(lock.has_value());
  CHECK(lock->held());
  CHECK(waits == 0);
}
