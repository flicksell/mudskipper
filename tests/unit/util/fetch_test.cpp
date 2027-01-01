#include "doctest/doctest.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "test_support.hpp"
#include "util/fetch.hpp"
#include "util/filelock.hpp"
#include "util/process.hpp"

namespace fs = std::filesystem;
using test::make_zip;
using test::names_in;
using test::ZipEntry;

namespace {

bool is_executable(const fs::path& file) {
  return (fs::status(file).permissions() & fs::perms::owner_exec) != fs::perms::none;
}

// Whether `file` was left without the executable bit. Windows has no such bit: every file
// reads as executable there, so only that the bit is set where it should be can be checked.
bool lacks_executable_bit([[maybe_unused]] const fs::path& file) {
#ifdef _WIN32
  return true;
#else
  return !is_executable(file);
#endif
}

using mud::extract;

// --- A minimal tar writer, for entries that the `tar` program refuses to create. ---

std::string octal(std::size_t value, int digits) {
  std::string text(static_cast<std::size_t>(digits), '0');
  for (auto digit = text.rbegin(); digit != text.rend(); ++digit, value /= 8) {
    *digit = static_cast<char>('0' + value % 8);
  }
  return text;
}

struct TarEntry {
  std::string name;
  std::string content;
  char type = '0';  // '0' a regular file, '1' a hard link, '2' a symbolic link, '5' a folder
  std::string link = {}; // the target of a link
  std::string mode = {}; // seven octal digits; empty: by the type
};

std::string make_tar(const std::vector<TarEntry>& entries) {
  std::string file;
  for (const TarEntry& entry : entries) {
    std::string header(512, '\0');
    const auto field = [&](std::size_t offset, const std::string& text) {
      header.replace(offset, text.size(), text);
    };
    field(0, entry.name.substr(0, 100)); // a longer name would need the prefix field
    field(100, !entry.mode.empty() ? entry.mode
               : entry.type == '0' ? "0000644" : entry.type == '5' ? "0000755" : "0000777");
    field(108, "0000000"); // owner
    field(116, "0000000"); // group
    field(124, octal(entry.content.size(), 11));
    field(136, "00000000000"); // modification time
    field(148, "        ");    // the checksum counts as spaces while it is computed
    field(156, std::string(1, entry.type));
    field(157, entry.link.substr(0, 100));
    field(257, "ustar");
    field(263, "00");
    std::size_t sum = 0;
    for (const char c : header) {
      sum += static_cast<unsigned char>(c);
    }
    header.replace(148, 7, octal(sum, 6) + '\0');

    file += header + entry.content;
    file.resize((file.size() + 511) / 512 * 512, '\0'); // pad the entry to a whole block
  }
  file.resize(file.size() + 1024, '\0'); // the archive ends with two empty blocks
  return file;
}

// A pax header for the next entry: each pair a key and its value.
TarEntry pax(const std::vector<std::pair<std::string, std::string>>& records) {
  std::string content;
  for (const auto& [key, value] : records) {
    const std::string rest = " " + key + "=" + value + "\n";
    std::size_t length = rest.size() + 1;
    while (std::to_string(length).size() + rest.size() != length) {
      ++length;
    }
    content += std::to_string(length) + rest;
  }
  return {"PaxHeaders/next", content, 'x'};
}

std::string make_tar(const std::string& name, const std::string& content) {
  return make_tar(std::vector<TarEntry>{{name, content}});
}

mud::Command tar(std::vector<std::string> args, const fs::path& cwd) {
  mud::Command command;
  command.program = test::tar_program();
  command.args = std::move(args);
  command.cwd = cwd;
  return command;
}

} // namespace

TEST_CASE("download fetches a file:// URL into place") {
  test::TempDir temp;
  const std::string content = std::string("payload\n\0\xff", 10) + std::string(300000, 'p');
  test::put(temp.path / "source" / "tool.tar.gz", content);
  const fs::path dest = temp.path / "downloads" / "nested" / "tool.tar.gz";

  auto result = mud::download("file://" + (temp.path / "source" / "tool.tar.gz").string(), dest);
  REQUIRE(result.has_value());
  CHECK(test::get(dest) == content);
  CHECK(names_in(dest.parent_path()) ==
        std::vector<std::string>{"tool.tar.gz"}); // no temporary file left

  // An existing file is replaced.
  test::put(temp.path / "source" / "newer", "newer");
  REQUIRE(mud::download("file://" + (temp.path / "source" / "newer").string(), dest).has_value());
  CHECK(test::get(dest) == "newer");
  CHECK(names_in(dest.parent_path()) == std::vector<std::string>{"tool.tar.gz"});
}

TEST_CASE("download fails without leaving anything behind") {
  test::TempDir temp;
  const std::string url = "file://" + (temp.path / "missing.tar.gz").string();
  const fs::path dest = temp.path / "downloads" / "tool.tar.gz";

  auto result = mud::download(url, dest);
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().message.find(url) != std::string::npos);
  CHECK(result.error().message.find('\n') == std::string::npos);
  CHECK(names_in(dest.parent_path()).empty());

  // Fetched, but it cannot be put in place: the temporary file is removed again.
  const fs::path occupied = temp.path / "occupied";
  test::put(occupied / "inside.txt", "keep");
  test::put(temp.path / "source.txt", "content");
  auto blocked = mud::download("file://" + (temp.path / "source.txt").string(), occupied);
  REQUIRE_FALSE(blocked.has_value());
  CHECK(blocked.error().message.find(occupied.string()) != std::string::npos);
  CHECK(names_in(temp.path) == std::vector<std::string>{"downloads", "occupied", "source.txt"});
  CHECK(names_in(occupied) == std::vector<std::string>{"inside.txt"});

  // A failed download leaves an earlier file alone.
  test::put(dest, "earlier");
  CHECK_FALSE(mud::download(url, dest).has_value());
  CHECK(test::get(dest) == "earlier");
  CHECK(names_in(dest.parent_path()) == std::vector<std::string>{"tool.tar.gz"});
}

TEST_CASE("extract unpacks what the system tar packed") {
  test::TempDir temp;
  const fs::path source = temp.path / "source";
  test::put(source / "tool-1.0" / "README.txt", "read me\n");
  test::put(source / "tool-1.0" / "bin" / "tool", "#!/bin/sh\necho tool\n");
  test::put(source / "tool-1.0" / "share" / "deep" / "data.bin", std::string(100000, 'd'));
  fs::permissions(source / "tool-1.0" / "bin" / "tool", fs::perms::owner_all);

  for (const char* name : {"tool.tar.gz", "tool.tgz", "tool.tar"}) {
    CAPTURE(name);
    const fs::path archive = temp.path / name;
    auto packed = mud::capture(tar(
        {std::string(name) == "tool.tar" ? "-cf" : "-czf", archive.string(), "tool-1.0"}, source));
    REQUIRE(packed.has_value());
    REQUIRE(packed->exit_code == 0);

    const fs::path out = temp.path / "out" / name; // does not exist yet
    auto result = extract(archive, out);
    REQUIRE(result.has_value());
    CHECK(names_in(out) == std::vector<std::string>{"tool-1.0"});
    CHECK(test::get(out / "tool-1.0" / "README.txt") == "read me\n");
    CHECK(test::get(out / "tool-1.0" / "bin" / "tool") == "#!/bin/sh\necho tool\n");
    CHECK(test::get(out / "tool-1.0" / "share" / "deep" / "data.bin") == std::string(100000, 'd'));
    CHECK(is_executable(out / "tool-1.0" / "bin" / "tool"));
    CHECK(lacks_executable_bit(out / "tool-1.0" / "README.txt"));
  }
}

#ifndef _WIN32
// Linux runs no file that a process has open for writing, and what is started while the file is
// written begins as a copy of this process. As when CMake and Ninja are installed at once.
TEST_CASE("a program runs as soon as it is unpacked, whatever was started meanwhile") {
  test::TempDir temp;
  // Large enough for others to be started while it is written.
  const std::string script = "#!/bin/sh\nexit 0\n" + std::string(8 << 20, '#');
  fs::path archive;
  SUBCASE("from a zip archive") {
    archive = temp.path / "tool.zip";
    test::put(archive, make_zip({{"tool", script, 0100755}}));
  }
  SUBCASE("from a tarball") {
    archive = temp.path / "tool.tar.gz";
    test::put(temp.path / "content/tool", script);
    fs::permissions(temp.path / "content/tool", fs::perms::owner_all);
    mud::Command tar;
    tar.program = test::tar_program();
    tar.args = {"-czf", archive.string(), "-C", (temp.path / "content").string(), "tool"};
    REQUIRE(mud::capture(tar).has_value());
  }

  // Under a lock, as an install is: a copy of this process waits beside each program.
  const auto lock = mud::lock_file(temp.path / "a.lock");
  REQUIRE(lock.has_value());
  std::atomic<bool> done = false;
  std::thread others([&] {
    mud::Command other;
    other.program = "/bin/sh";
    other.args = {"-c", "sleep 0.02"};
    while (!done) {
      (void)mud::capture(other);
    }
  });
  std::string failure;
  for (int i = 0; i < 40 && failure.empty(); ++i) {
    const fs::path folder = temp.path / ("unpacked" + std::to_string(i));
    if (const auto unpacked = extract(archive, folder); !unpacked) {
      failure = unpacked.error().message;
      break;
    }
    mud::Command tool;
    tool.program = folder / "tool";
    if (const auto ran = mud::capture(tool); !ran) {
      failure = ran.error().message;
    }
    fs::remove_all(folder);
  }
  done = true;
  others.join();
  CHECK(failure == "");
}
#endif

TEST_CASE("extract rejects tar entries that would escape the destination") {
  test::TempDir temp;
  const fs::path out = temp.path / "a" / "b" / "out";

  test::put(temp.path / "dotdot.tar", make_tar("../escaped.txt", "bad"));
  auto dotdot = extract(temp.path / "dotdot.tar", out);
  REQUIRE_FALSE(dotdot.has_value());
  CHECK(dotdot.error().message.find("../escaped.txt") != std::string::npos);
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));

  test::put(temp.path / "nested.tar", make_tar("inside/../../escaped.txt", "bad"));
  CHECK_FALSE(extract(temp.path / "nested.tar", out).has_value());
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));

  const fs::path absolute = temp.path / "absolute.txt"; // still inside this test's own folder
  test::put(temp.path / "absolute.tar", make_tar(absolute.string(), "bad"));
  auto rejected = extract(temp.path / "absolute.tar", out);
  REQUIRE_FALSE(rejected.has_value());
  CHECK_FALSE(fs::exists(absolute));

  // Names Windows reads as `..` are refused on every platform; a drive only where it is one.
  std::vector<std::string> windows_names = {"..\\escaped.txt", "inside\\..\\..\\escaped.txt",
                                            ".. /escaped.txt", ".../escaped.txt"};
  if (test::on_windows) {
    windows_names.push_back("C:escaped.txt");
  }
  for (const std::string& name : windows_names) {
    CAPTURE(name);
    test::put(temp.path / "windows.tar", make_tar(name, "bad"));
    CHECK_FALSE(mud::extract(temp.path / "windows.tar", out).has_value());
    CHECK_FALSE(fs::exists(out));
  }

  // The same writer with a harmless name unpacks, so the rejections above are about the names.
  test::put(temp.path / "fine.tar", make_tar("inside/fine.txt", "good"));
  REQUIRE(extract(temp.path / "fine.tar", out).has_value());
  CHECK(test::get(out / "inside" / "fine.txt") == "good");
}

TEST_CASE("extract does not throw for entry names that are not UTF-8") {
  // Windows' tar lists names in the system's code page, and a std::filesystem::path made from
  // bytes that are not UTF-8 throws there. Whether the entry unpacks depends on the file system
  // (APFS refuses such names); either way the answer is a result.
  test::TempDir temp;
  const std::string latin1 = "caf\xe9.txt";

  test::put(temp.path / "latin1.tar", make_tar(latin1, "x"));
  CHECK_NOTHROW((void)extract(temp.path / "latin1.tar", temp.path / "tar-out"));

  test::put(temp.path / "latin1.zip", make_zip({{latin1, "x"}}));
  CHECK_NOTHROW((void)extract(temp.path / "latin1.zip", temp.path / "zip-out"));

  // A UTF-8 name unpacks under its own spelling everywhere, on Windows also with a character
  // the system's code page does not hold (Boost has `utf8-test-\u00df\u00b5\u2122\u2203`).
  test::put(temp.path / "utf8.tar", make_tar("caf\xc3\xa9-\xe2\x88\x83/fine.txt", "good"));
  REQUIRE(extract(temp.path / "utf8.tar", temp.path / "utf8-out").has_value());
  CHECK(test::get(temp.path / "utf8-out" / fs::path(u8"caf\u00e9-\u2203") / "fine.txt") ==
        "good");
}

TEST_CASE("extract rejects tar symbolic links that lead outside the destination") {
  test::TempDir temp;
  const fs::path out = temp.path / "a" / "b" / "out";
  test::put(temp.path / "a" / "b" / "outside" / "x", "outside");

  const std::vector<std::vector<TarEntry>> archives = {
      {{"good.txt", "good"}, {"rel", "", '2', "../outside/x"}},
      {{"abs", "", '2', (temp.path / "a" / "b" / "outside" / "x").string()}},
      {{"etc", "", '2', "/etc"}},
      {{"deep/er/link", "", '2', "../../../outside"}},
      {{"dangling", "", '2', "missing/../../outside/none"}},
#ifndef _WIN32
      // Each link alone stays inside; followed one after the other they lead out. (Windows
      // takes ".." off a path before it follows links, so there this one stays inside.)
      {{"p/q/r/top", "", '2', "../../.."}, {"z", "", '2', "p/q/r/top/.."}},
#endif
  };
  for (const std::vector<TarEntry>& entries : archives) {
    CAPTURE(entries.back().name);
    test::put(temp.path / "links.tar", make_tar(entries));
    auto result = extract(temp.path / "links.tar", out);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().message.find(entries.back().name) != std::string::npos);
    CHECK(result.error().message.find('\n') == std::string::npos);
    CHECK_FALSE(fs::exists(fs::symlink_status(out)));
    CHECK(names_in(temp.path / "a" / "b") == std::vector<std::string>{"outside"});
  }

  // Nothing is written through a link, wherever in the archive it is.
  test::put(temp.path / "through.tar",
            make_tar({{"link", "", '2', "../outside"}, {"link/written.txt", "bad"}}));
  auto through = extract(temp.path / "through.tar", out);
  REQUIRE_FALSE(through.has_value());
  CHECK_FALSE(through.error().message.ends_with("."));
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "outside" / "written.txt"));
  CHECK(names_in(temp.path / "a" / "b") == std::vector<std::string>{"outside"});

  // Through the same link under another spelling, which Windows does not tell apart.
  test::put(temp.path / "spelled.tar", make_tar({{"Link", "", '2', "../outside"},
                                                 {"./link//written.txt", "bad"}}));
  CHECK_FALSE(extract(temp.path / "spelled.tar", out).has_value());
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "outside" / "written.txt"));
}

TEST_CASE("extract keeps tar symbolic links that stay inside the destination") {
  test::TempDir temp;
  test::put(temp.path / "links.tar",
            make_tar({{"pkg/bin/tool", "tool"},
                      {"pkg/tool", "", '2', "bin/tool"},
                      {"pkg/bin/same", "", '2', "../bin/./tool"},
                      {"pkg/folder", "", '2', "bin"},
                      {"pkg/self", "", '2', "."}}));
  const fs::path out = temp.path / "out";
  auto result = extract(temp.path / "links.tar", out);
  REQUIRE(result.has_value());
  CHECK(fs::is_symlink(out / "pkg" / "tool"));
  CHECK(test::get(out / "pkg" / "tool") == "tool");
  CHECK(test::get(out / "pkg" / "bin" / "same") == "tool");
  CHECK(test::get(out / "pkg" / "folder" / "tool") == "tool");
  CHECK(test::get(out / "pkg" / "self" / "bin" / "tool") == "tool");
}

TEST_CASE("extract refuses a hard link to a file outside the destination") {
  test::TempDir temp;
  const fs::path outside = temp.path / "a" / "b" / "outside.txt";
  test::put(outside, "outside");
  const fs::path out = temp.path / "a" / "b" / "out";
  // Where the file is as seen from `out`, and from the folder beside it that is unpacked into.
  const std::string bad = "overwritten";
  const std::vector<std::pair<std::string, std::vector<TarEntry>>> archives = {
      {"relative", {{"hard", "", '1', "../outside.txt"}}},
      {"absolute", {{"hard", "", '1', outside.string()}}},
      {"backslash", {{"hard", "", '1', "..\\outside.txt"}}},
      {"deeper", {{"in/hard", "", '1', "in/../../outside.txt"}}},
      // With content of its own, which goes to the file the link leads to when it is made.
      {"with content", {pax({{"size", "11"}}), {"hard", bad, '1', "../outside.txt"}}},
      {"name and link in the pax header",
       {pax({{"size", "11"}, {"path", "hard"}, {"linkpath", "../outside.txt"}}),
        {"other", bad, '1', "other"}}},
      // By way of a symbolic link of the archive.
      {"through a link",
       {{"up", "", '2', ".."}, {"hard", "", '1', "up/outside.txt"}, {"hard", bad}}},
      // Then written to under the link's name.
      {"then a file", {{"hard", "", '1', "../outside.txt"}, {"hard", bad}}},
  };
  for (const auto& [name, entries] : archives) {
    CAPTURE(name);
    test::put(temp.path / "hard.tar", make_tar(entries));
    auto result = extract(temp.path / "hard.tar", out);
    CHECK_FALSE(result.has_value());
    CHECK(test::get(outside) == "outside");
    CHECK(fs::hard_link_count(outside) == 1);
    CHECK(names_in(temp.path / "a" / "b") == std::vector<std::string>{"outside.txt"});
  }

  // One to nothing, or to a file that comes later.
  test::put(temp.path / "later.tar", make_tar({{"hard", "", '1', "file"}, {"file", "x"}}));
  auto later = extract(temp.path / "later.tar", out);
  REQUIRE_FALSE(later.has_value());
  CHECK(later.error().message.find("entry hard is a hard link to file") != std::string::npos);
}

TEST_CASE("extract makes a hard link inside the archive a file of its own") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";
  test::put(temp.path / "hard.tar",
            make_tar({{"lib/tool", "tool", '0', "", "0000755"},
                      {"lib/same", "", '1', "lib/tool"},
                      {"again", "", '1', "./lib//same"},
                      pax({{"size", "4"}}),
                      {"stored", "tool", '1', "lib/tool"},
                      {"link", "", '2', "lib/tool"},
                      {"link2", "", '1', "link"},
                      {"itself", "own"},
                      {"itself", "", '1', "itself"},
                      {"after", "after"}}));
  auto result = extract(temp.path / "hard.tar", out);
  REQUIRE_MESSAGE(result.has_value(), result.error().message);
  for (const char* name : {"lib/tool", "lib/same", "again", "stored"}) {
    CAPTURE(name);
    CHECK(test::get(out / name) == "tool");
    CHECK(fs::hard_link_count(out / name) == 1);
    CHECK(is_executable(out / name));
  }
  CHECK(test::get(out / "link2") == "tool");
  CHECK(test::get(out / "itself") == "own");
  CHECK(test::get(out / "after") == "after");
}

TEST_CASE("extract refuses devices, pipes and names of Windows devices") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";
  for (const char type : {'3', '4', '6', 'S', 'M', 'Z'}) {
    CAPTURE(type);
    test::put(temp.path / "odd.tar", make_tar({{"fine", "fine"}, {"odd", "", type}}));
    auto result = extract(temp.path / "odd.tar", out);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().message.find("entry odd is ") != std::string::npos);
    CHECK_FALSE(fs::exists(out));
  }
  for (const char* name : {"NUL", "docs/aux.txt", "COM1", "file:stream"}) {
    CAPTURE(name);
    test::put(temp.path / "device.tar", make_tar(name, "x"));
    CHECK(extract(temp.path / "device.tar", out / "device").has_value() == !test::on_windows);
    test::put(temp.path / "device.zip", make_zip({{name, "x"}}));
    CHECK(extract(temp.path / "device.zip", out / "zip").has_value() == !test::on_windows);
    test::put(temp.path / "device.nupkg", make_zip({{"../out.txt", "x"}}));
    CHECK_FALSE(extract(temp.path / "device.nupkg", out / "nupkg").has_value());
    if (!test::on_windows) {
      fs::remove_all(out);
    }
  }
}

TEST_CASE("extract writes no entry through a link, and the last entry of a name counts") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";
  // `link?` and `link_` are one name on Windows, where `?` is in no name.
  test::put(temp.path / "rewritten.tar", make_tar({{"link?", "", '2', "inside"},
                                                   {"inside/a", "a"},
                                                   {"link_/b", "b"}}));
  auto rewritten = extract(temp.path / "rewritten.tar", out);
  CHECK(rewritten.has_value() == !test::on_windows);
  CHECK_FALSE(fs::exists(out / "inside" / "b"));
  fs::remove_all(out);

  test::put(temp.path / "twice.tar", make_tar({{"a", "first"},
                                               {"a", "second"},
                                               {"b", "", '2', "a"},
                                               {"b", "file"},
                                               {"c", "file"},
                                               {"c", "", '2', "a"}}));
  auto twice = extract(temp.path / "twice.tar", out);
  REQUIRE_MESSAGE(twice.has_value(), twice.error().message);
  CHECK(test::get(out / "a") == "second");
  CHECK_FALSE(fs::is_symlink(out / "b"));
  CHECK(test::get(out / "b") == "file");
  CHECK(test::get(out / "c") == "second");
}

TEST_CASE("extract reads long names, times and the other headers of a tar archive") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";
  const std::string folder = std::string(60, 'f') + "/" + std::string(60, 'g');
  const TarEntry gnu_name{"././@LongLink", folder + "/gnu.txt" + std::string(1, '\0'), 'L'};
  test::put(temp.path / "long.tar",
            make_tar({{"pax_global_header", pax({{"comment", "a commit"}}).content, 'g'},
                      {"label", "", 'V'},
                      gnu_name,
                      {"cut short", "gnu"},
                      pax({{"path", folder + "/pax.txt"}, {"mtime", "1700000000.25"}}),
                      {"cut short", "pax"},
                      {"._plain", std::string("\0\5\x16\7 of macOS", 13)},
                      {"._own", "a file"},
                      {"plain/", ""}, // a folder, as programs before POSIX wrote one
                      {"writable", "w", '0', "", "0000666"}}));
  auto result = extract(temp.path / "long.tar", out);
  REQUIRE_MESSAGE(result.has_value(), result.error().message);
  CHECK(test::get(out / folder / "gnu.txt") == "gnu");
  CHECK(test::get(out / folder / "pax.txt") == "pax");
  CHECK(fs::is_directory(out / "plain"));
  // Later than the time of the other files, 1970: `make` compares them.
  CHECK(fs::last_write_time(out / folder / "pax.txt") >
        fs::last_write_time(out / folder / "gnu.txt"));
  CHECK(fs::last_write_time(out / folder / "pax.txt") < fs::file_time_type::clock::now());
#ifndef _WIN32
  CHECK((fs::status(out / "writable").permissions() &
         (fs::perms::group_write | fs::perms::others_write)) == fs::perms::none);
#endif
  CHECK(names_in(out) == std::vector<std::string>{"._own", std::string(60, 'f'), "plain", "writable"});

  // Cut off inside an entry, a header changed after its checksum, and a size that is no number.
  const std::string whole = make_tar("file.txt", std::string(2000, 'x'));
  std::string changed = whole;
  changed[0] = 'g';
  for (const std::string& bad : {whole.substr(0, 1024), whole.substr(0, 700), changed}) {
    test::put(temp.path / "bad.tar", bad);
    auto failed = extract(temp.path / "bad.tar", temp.path / "bad");
    CHECK_FALSE(failed.has_value());
    CHECK_FALSE(fs::exists(temp.path / "bad"));
  }
}

TEST_CASE("extract reads bzip2, xz and zstd, of several streams too, and tells when one is cut") {
  // A tar archive of `lib-1.0/README.txt`, "read me\n" 4000 times. The first two are halves
  // compressed on their own, the xz ones with a CRC-64 and a SHA-256.
  const std::string bzip2(
    "\x42\x5a\x68\x39\x31\x41\x59\x26\x53\x59\x3c\x52\xbf\x6a\x00\x1d\x6a\xdf\x80\xd8\x10\x40"
    "\x03\xf7\x80\x26\x03\x10\x00\x76\x26\x1e\x40\x08\x00\x20\x00\x95\x04\xaa\x69\x89\x90\x0d"
    "\x07\xa8\xc8\x00\x0a\x55\x4d\x47\xa4\x68\x6d\x4d\x0d\x03\x69\x3d\x4c\xd3\xff\x73\x05\x96"
    "\x9b\x59\x63\x63\x6c\xb3\x02\xa3\x0c\xc0\xa8\xcf\x87\xd6\xdc\xb6\x54\x1d\x48\xb0\x22\xb0"
    "\x47\xe2\xd6\x23\x97\x02\x84\x63\x1a\x3d\xca\xc9\xb6\xe9\x19\x49\xf2\x52\x00\x04\xd3\x47"
    "\xe7\x3e\x60\x54\x68\x05\x46\x60\x54\x69\xfd\xc8\x0a\x8c\x70\xaa\xa5\x1a\xf5\xd7\x5d\x35"
    "\xdf\xeb\xd8\x5d\xc9\x14\xe1\x42\x40\xf1\x4a\xfd\xa8\x42\x5a\x68\x39\x31\x41\x59\x26\x53"
    "\x59\x23\xa2\xa5\xd2\x00\x17\xc4\x71\x80\xc0\x10\x00\x02\x40\x00\x26\x02\x10\x00\x00\x08"
    "\x20\x00\x74\x0a\x55\x03\x1a\x81\x4a\xa7\xa8\x3d\x43\xe8\x33\x14\x5a\x0a\xa7\x1a\x0a\xa6"
    "\x02\xa9\xa0\xaa\x70\x15\x4c\x05\x53\x01\x54\xdd\x54\xa9\x9c\x83\xf1\x77\x24\x53\x85\x09"
    "\x02\x3a\x2a\x5d\x20",
      225);
  const std::string xz(
    "\xfd\x37\x7a\x58\x5a\x00\x00\x04\xe6\xd6\xb4\x46\x02\x00\x21\x01\x16\x00\x00\x00\x74\x2f"
    "\xe5\xa3\xe0\x4f\xff\x00\x87\x5d\x00\x36\x1a\x48\x66\x29\x8a\x8f\xe7\x55\x75\x1f\x4a\xef"
    "\x62\xbc\x32\x77\xde\x7a\x73\x1a\x25\xe2\xf6\x40\xae\xd4\x08\x36\xac\xdd\xd1\xb4\xc8\xea"
    "\x9a\x00\xc6\xfb\x1a\x19\xd7\x7a\xc8\x41\xe1\xc7\x45\xab\xd1\x58\xb7\x9a\xcf\x19\xe9\xdb"
    "\xc7\x87\xa4\xc3\x51\x93\x8d\x71\x62\x35\x95\x10\x37\xd4\x5b\x2d\xca\x36\xcb\x6b\x08\x8a"
    "\x56\xf5\xa9\x27\xb8\x68\xac\xea\x57\xd0\x18\xeb\x00\xdc\x09\x82\xb7\x73\x4d\x44\x91\x8a"
    "\xd8\xaf\x5e\xe0\x0b\xd9\x1f\x03\x87\xb4\x48\x82\x3a\x9e\xcd\x41\x72\x23\x8f\x29\xdc\x5e"
    "\x38\x8a\xcd\xff\x4e\x90\xa7\xf8\x38\x89\x3e\x00\x00\x00\x2a\x81\xa2\xe2\x52\xa0\xee\xd5"
    "\x00\x01\xa3\x01\x80\xa0\x01\x00\x37\x44\x87\x4c\xb1\xc4\x67\xfb\x02\x00\x00\x00\x00\x04"
    "\x59\x5a\xfd\x37\x7a\x58\x5a\x00\x00\x0a\xe1\xfb\x0c\xa1\x02\x00\x21\x01\x16\x00\x00\x00"
    "\x74\x2f\xe5\xa3\xe0\x4f\xff\x00\x46\x5d\x00\x39\x19\x48\x48\x66\xd2\x4c\xc7\x3d\x87\xd5"
    "\xe0\xb3\x94\x6e\x13\x1d\x1e\x38\xd8\xbe\x30\x8f\xcf\xb3\xa0\x35\x6d\xcf\xd6\x78\xa4\x7d"
    "\x31\xfe\xfc\xd3\xa4\x95\x46\x66\xb3\xc0\x5f\x0a\x4d\x16\x31\x15\xed\x0e\x89\xae\x7c\xcb"
    "\x07\xbf\x18\x23\xe3\x73\xc3\x0a\x3c\xa2\x0b\x0f\x37\xc1\x00\x00\x00\x00\x42\x7c\xef\x03"
    "\x0c\xfa\x80\x97\x16\x9a\x73\x49\x06\x54\xe7\xe7\x04\x33\x42\x3d\xe7\xfe\xc0\xb6\x1d\x11"
    "\x14\xb7\xb5\xb3\x04\x49\x00\x01\x7a\x80\xa0\x01\x00\x00\xda\x39\xa3\x94\xb6\xe9\xdf\x1c"
    "\x02\x00\x00\x00\x00\x0a\x59\x5a",
      360);
  const std::string zstd(
    "\x28\xb5\x2f\xfd\x04\x68\xb5\x02\x00\x72\x04\x0f\x11\x90\x7d\x00\x00\xe7\x08\x8f\xd0\x92"
    "\x35\xdc\x48\xab\xcd\x43\xcc\x14\x0e\xa6\x0d\x12\xce\xeb\xff\x7e\x61\xc6\xda\x3f\x78\x42"
    "\xe8\xcb\xfb\xff\x79\xa5\x8e\x41\xa7\xf8\xff\x49\xea\xfd\x9c\xf4\x9e\x77\x1e\xcd\xb1\xd5"
    "\x1e\xf9\x51\x44\xa4\x35\x08\x20\x40\x1f\xfc\x40\x5e\xd4\xf3\xec\x7c\x9e\x3a\x00\x53\xa7"
    "\x03\x83\x02\x58\x47\x81\x1d\x6c\x1c\xc0\x35",
      99);
  std::string readme;
  for (int line = 0; line < 4000; ++line) {
    readme += "read me\n";
  }
  test::TempDir temp;
  for (const auto& [name, bytes] :
       std::map<std::string, std::string>{{"bzip2", bzip2}, {"xz", xz}, {"zstd", zstd}}) {
    CAPTURE(name);
    test::put(temp.path / name, bytes);
    CHECK(mud::archive_kind(temp.path / name) == mud::ArchiveKind::tar);
    auto result = extract(temp.path / name, temp.path / "out" / name);
    REQUIRE_MESSAGE(result.has_value(), result.error().message);
    CHECK(test::get(temp.path / "out" / name / "lib-1.0" / "README.txt") == readme);

    std::string damaged = bytes;
    damaged[bytes.size() / 3] = static_cast<char>(damaged[bytes.size() / 3] ^ 0x55);
    for (const std::string& bad : {bytes.substr(0, bytes.size() / 3), damaged}) {
      test::put(temp.path / "bad", bad);
      auto failed = extract(temp.path / "bad", temp.path / "out" / "bad");
      REQUIRE_FALSE(failed.has_value());
      CHECK(failed.error().message.find('\n') == std::string::npos);
      CHECK_FALSE(fs::exists(temp.path / "out" / "bad"));
    }
  }
}

TEST_CASE("extract removes what it unpacked when it fails, and only that") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";
  test::put(out / "keep.txt", "keep");
  test::put(temp.path / "bad.tar",
            make_tar({{"new/file.txt", "new"}, {"new/link", "", '2', "../../elsewhere"}}));
  auto failed = extract(temp.path / "bad.tar", out);
  REQUIRE_FALSE(failed.has_value());
  CHECK(names_in(out) == std::vector<std::string>{"keep.txt"});
  CHECK(names_in(temp.path) == std::vector<std::string>{"bad.tar", "out"});

  // A good archive adds to an existing folder.
  test::put(temp.path / "good.tar", make_tar("new/file.txt", "new"));
  auto good = extract(temp.path / "good.tar", out);
  REQUIRE_MESSAGE(good.has_value(), good.error().message);
  CHECK(names_in(out) == std::vector<std::string>{"keep.txt", "new"});
  CHECK(test::get(out / "new" / "file.txt") == "new");
  CHECK(names_in(temp.path) == std::vector<std::string>{"bad.tar", "good.tar", "out"});

  // It never replaces what is there.
  auto again = extract(temp.path / "good.tar", out);
  REQUIRE_FALSE(again.has_value());
  CHECK(again.error().message.find((out / "new").string()) != std::string::npos);
  CHECK(names_in(out) == std::vector<std::string>{"keep.txt", "new"});
  CHECK(names_in(temp.path) == std::vector<std::string>{"bad.tar", "good.tar", "out"});
}

TEST_CASE("extract says what is wrong with a compressed archive") {
  test::TempDir temp;
  // gzip's magic, then nothing gzip can read.
  test::put(temp.path / "not-a-tar.tar.gz", std::string("\x1f\x8b", 2) + "this is not gzip");
  auto result = extract(temp.path / "not-a-tar.tar.gz", temp.path / "out");
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().message.ends_with("not-a-tar.tar.gz: its gzip data is damaged"));
}

TEST_CASE("extract stops at what an archive may unpack to, and leaves nothing") {
  test::TempDir temp;
  const std::string kilobyte(1024, 'k');
  test::put(temp.path / "four.tar", make_tar({{"a/1", kilobyte}, {"a/2", kilobyte},
                                              {"a/3", kilobyte}, {"a/4", kilobyte}}));
  test::put(temp.path / "four.zip", make_zip({{"a/1", kilobyte}, {"a/2", kilobyte},
                                              {"a/3", kilobyte}, {"a/4", kilobyte}}));
  // A link of a file is a copy of it: 100 bytes of archive for each.
  test::put(temp.path / "links.tar", make_tar({{"a/1", kilobyte}, {"a/2", "", '1', "a/1"},
                                               {"a/3", "", '1', "a/1"}, {"a/4", "", '1', "a/1"}}));
  // What is not written counts as well: a later entry of the name replaces the earlier one.
  test::put(temp.path / "same.tar", make_tar({{"a/1", kilobyte}, {"a/1", kilobyte},
                                              {"a/1", kilobyte}, {"a/1", kilobyte}}));

  struct Limited {
    mud::UnpackLimits limits;
    std::string message; // empty: it unpacks
  };
  const std::vector<Limited> cases = {
      {{8192, 4, 0, 0}, ""}, // with what a tar file puts around the files
      {{4095, 0, 0, 0}, "it unpacks to over 0 MB"},
      {{0, 3, 0, 0}, "it holds over 3 entries"},
      {{0, 0, 0, 0}, ""},
  };
  for (const char* name : {"four.tar", "four.zip", "links.tar", "same.tar"}) {
    for (const Limited& limited : cases) {
      CAPTURE(name);
      CAPTURE(limited.message);
      const fs::path out = temp.path / "out";
      const auto result = extract(temp.path / name, out, limited.limits);
      REQUIRE(result.has_value() == limited.message.empty());
      if (!result) {
        CHECK(result.error().message.find(name) != std::string::npos);
        CHECK(result.error().message.find(limited.message) != std::string::npos);
        CHECK(result.error().help.find("MUD_UNPACK_LIMITS=off") != std::string::npos);
        CHECK((!fs::exists(out) || names_in(out).empty()));
      }
      fs::remove_all(out);
      CHECK(names_in(temp.path) == std::vector<std::string>{"four.tar", "four.zip", "links.tar",
                                                            "same.tar"});
    }
  }
}

TEST_CASE("the size of an archive limits what it unpacks to only beyond a size") {
  mud::UnpackMeter meter(1000, {0, 0, 10, 50'000});
  CHECK(meter.add_bytes(50'000).has_value()); // 50 times, but little
  const auto more = meter.add_bytes(1);
  REQUIRE_FALSE(more.has_value());
  CHECK(more.error().message.find("over 10 times its size of 1000 bytes") != std::string::npos);

  mud::UnpackMeter large(100'000, {0, 0, 10, 50'000});
  CHECK(large.add_bytes(1'000'000).has_value());
  CHECK_FALSE(large.add_bytes(100'000).has_value());

  // A count that would run over is the most there is.
  mud::UnpackMeter huge(1, {std::uint64_t{1} << 40, 0, 0, 0});
  CHECK(huge.add_bytes(1).has_value());
  CHECK_FALSE(huge.add_bytes(~std::uint64_t{0}).has_value());
}

TEST_CASE("MUD_UNPACK_LIMITS=off takes the limits away, and nothing else does") {
  for (const char* value : {"", "0", "OFF", "on"}) {
    const test::ScopedEnv env("MUD_UNPACK_LIMITS", value);
    CHECK(mud::unpack_limits().bytes == mud::UnpackLimits{}.bytes);
  }
  const test::ScopedEnv env("MUD_UNPACK_LIMITS", "off");
  const mud::UnpackLimits limits = mud::unpack_limits();
  CHECK(limits.bytes == 0);
  CHECK(limits.entries == 0);
  CHECK(limits.ratio == 0);
}

TEST_CASE("extract refuses a tar entry with a name no system could open") {
  test::TempDir temp;
  const std::string name(5000, 'n');
  for (const char* key : {"path", "linkpath"}) {
    CAPTURE(key);
    test::put(temp.path / "long.tar", make_tar({pax({{key, name}}), {"a", "", '2', "b"}}));
    CHECK_FALSE(extract(temp.path / "long.tar", temp.path / "out").has_value());
  }
}

TEST_CASE("extract unpacks a .zip in-process and restores the executable bit") {
  test::TempDir temp;
  const std::string binary = std::string("\x7f"
                                         "ELF\0\xff",
                                         6) +
                             std::string(70000, 'b');
  test::put(temp.path / "tool.zip",
            make_zip({
                {"tool-1.0/", "", 040755},
                {"tool-1.0/README.txt", "read me\n", 0100644},
                {"tool-1.0/bin/tool", "#!/bin/sh\necho tool\n", 0100755},
                {"tool-1.0/lib/deep/data.bin", binary, 0100644},
                {"tool-1.0/deflated.txt", "stored inside a deflate stream\n", 0100644, true},
                {"tool-1.0/deflated-tool", "#!/bin/sh\n", 0100755, true},
                {"tool-1.0/empty-folder/", "", 040755},
                {"tool-1.0/empty-file", "", 0100644},
            }));

  const fs::path out = temp.path / "not" / "yet" / "there";
  auto result = extract(temp.path / "tool.zip", out);
  REQUIRE(result.has_value());
  CHECK(names_in(out) == std::vector<std::string>{"tool-1.0"});
  CHECK(test::get(out / "tool-1.0" / "README.txt") == "read me\n");
  CHECK(test::get(out / "tool-1.0" / "bin" / "tool") == "#!/bin/sh\necho tool\n");
  CHECK(test::get(out / "tool-1.0" / "lib" / "deep" / "data.bin") == binary);
  CHECK(test::get(out / "tool-1.0" / "deflated.txt") == "stored inside a deflate stream\n");
  CHECK(fs::is_directory(out / "tool-1.0" / "empty-folder"));
  CHECK(fs::is_regular_file(out / "tool-1.0" / "empty-file"));
  CHECK(fs::file_size(out / "tool-1.0" / "empty-file") == 0);

  CHECK(is_executable(out / "tool-1.0" / "bin" / "tool"));
  CHECK(is_executable(out / "tool-1.0" / "deflated-tool"));
  CHECK(lacks_executable_bit(out / "tool-1.0" / "README.txt"));
  CHECK(lacks_executable_bit(out / "tool-1.0" / "lib" / "deep" / "data.bin"));

#ifndef _WIN32
  // The unpacked program really runs. (On Windows a shell script is no program.)
  mud::Command tool;
  tool.program = out / "tool-1.0" / "bin" / "tool";
  auto ran = mud::capture(tool);
  REQUIRE(ran.has_value());
  CHECK(ran->out == "tool\n");
#endif
}

TEST_CASE("extract rejects zip entries that would escape the destination") {
  test::TempDir temp;
  const fs::path out = temp.path / "a" / "b" / "out";
  const fs::path absolute = temp.path / "absolute.txt"; // still inside this test's own folder

  std::vector<std::string> bad_names = {"../escaped.txt", "inside/../../escaped.txt", "..",
                                              absolute.string(), ".. /escaped.txt",
                                              "inside/.. ./.. /escaped.txt", "..\\escaped.txt",
                                              ".../escaped.txt"};
  if (test::on_windows) { // hazards there only, ordinary names elsewhere
    bad_names.insert(bad_names.end(), {"inside/NUL", "c:escaped.txt"});
  }
  for (const std::string& bad_name : bad_names) {
    CAPTURE(bad_name);
    test::put(temp.path / "bad.zip",
              make_zip({{"good.txt", "good"}, {bad_name, "bad"}, {"later.txt", "later"}}));
    auto result = extract(temp.path / "bad.zip", out);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().message.find((temp.path / "bad.zip").string()) != std::string::npos);
    CHECK(result.error().message.find('\n') == std::string::npos);
    CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));
    CHECK_FALSE(fs::exists(temp.path / "a" / "escaped.txt"));
    CHECK_FALSE(fs::exists(absolute));
    CHECK_FALSE(fs::exists(out)); // nothing is unpacked from an archive with a bad entry
  }
}

TEST_CASE("archive_entry_problem reads a path as Windows does, on every platform") {
  for (const char* name : {"x", "./x", "a/./b", "a/", "top/", "a//b", "..x", "x..", "a.b/c",
                           "x. /y", "CONSOLE.h", "com10.c", "lpt", "auxiliary.c", "nullx",
                           "a/ b", "caf\xc3\xa9/x"}) {
    CAPTURE(name);
    CHECK(mud::archive_entry_problem(name).empty());
  }
  const auto refused = [](std::string_view name, std::string_view part, bool everywhere = true) {
    CAPTURE(name);
    const std::string problem = mud::archive_entry_problem(name, true);
    CHECK(problem.find(part) != std::string::npos);
    // What can lead out of the folder is refused on every system; a name that is only a
    // hazard on Windows is an ordinary name elsewhere.
    CHECK(mud::archive_entry_problem(name, false).empty() == !everywhere);
  };
  // Leading out of the folder: `..`, also with the dots and spaces Windows drops after it.
  for (const char* name : {"..", "../x", "a/../../x", "..\\x", "a\\..\\..\\x", "x/.."}) {
    refused(name, "would be written outside the destination");
  }
  for (const char* name : {".. /x", ".../x", "a/.. ./x", "x/.. ", ". /x", " /x",
                           "a/ . /b"}) {
    refused(name, "dots and spaces only");
  }
  // Absolute: a root, a UNC share, a drive, with either separator.
  for (const char* name : {"/x", "\\x", "\\\\server\\share\\x", "//server/x"}) {
    refused(name, "its path is absolute");
  }
  for (const char* name : {"C:x", "C:/x", "c:\\x", "file.txt:stream", "a/b:c", "a/b::$DATA"}) {
    refused(name, "`:`", false);
  }
  for (const char* name : {"NUL", "nul.txt", "a/CON", "Com1.h", "lpt9", "COM0", "COM\xc2\xb9",
                           "AUX .c", "con.", "PRN ", "CONIN$", "conout$.x", "a/nul/b"}) {
    refused(name, "Windows device", false);
  }
  refused(std::string_view("a\0b", 3), "zero byte");
}

TEST_CASE("extract makes the symbolic links of a zip that stay inside it") {
  test::TempDir temp;
  // As GitHub's archive of QXlsx has it: the link comes before what it leads to.
  test::put(temp.path / "links.zip",
            make_zip({{"top/HelloWorld/QXlsx", "../QXlsx", 0120000},
                      {"top/QXlsx/", "", 0040755},
                      {"top/QXlsx/a.h", "// a\n", 0100644},
                      {"top/b.h", "QXlsx/a.h", 0120777, false, 19}}));
  const fs::path out = temp.path / "out";
  REQUIRE(extract(temp.path / "links.zip", out).has_value());
  CHECK(test::get(out / "top" / "QXlsx" / "a.h") == "// a\n");
  if (fs::is_symlink(out / "top" / "b.h")) { // Windows: only where this user may make links
    CHECK(fs::read_symlink(out / "top" / "HelloWorld" / "QXlsx").generic_string() == "../QXlsx");
    CHECK(test::get(out / "top" / "HelloWorld" / "QXlsx" / "a.h") == "// a\n");
    CHECK(test::get(out / "top" / "b.h") == "// a\n");
  } else {
    CHECK(test::on_windows);
    CHECK_FALSE(fs::exists(out / "top" / "b.h"));
  }
}

TEST_CASE("extract rejects a symbolic link of a zip that leads outside, or that is written through") {
  test::TempDir temp;
  const std::vector<std::vector<ZipEntry>> archives = {
      {{"link", "/etc", 0120777}},
      {{"link", "../victim", 0120777}},
      {{"a/link", "../../victim", 0120777}},
      {{"link", "", 0120777}},
      {{"link", std::string(5000, 'x'), 0120777}},
      {{"link", "a", 0120777}, {"link/escaped.txt", "x"}},
      {{"link", "a", 0120777}, {"link", "x"}},
      {{"link", "a", 0120777}, {"link/escaped.txt", "x", 0120777}},
      {{"deep/a/b", "../..", 0120777}, {"link", "deep/a/b/../../..", 0120777}},
  };
  for (std::size_t i = 0; i < archives.size(); ++i) {
    CAPTURE(i);
    if (test::on_windows && i + 1 == archives.size()) {
      continue; // Windows takes `..` off the text of a link before it follows any other
    }
    std::vector<ZipEntry> entries = archives[i];
    entries.push_back({"good.txt", "good"});
    test::put(temp.path / "link.zip", make_zip(entries));
    auto result = extract(temp.path / "link.zip", temp.path / "out");
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().message.find("cannot unpack") == 0);
    CHECK(result.error().message.find("link") != std::string::npos);
    CHECK_FALSE(fs::exists(temp.path / "out"));
    CHECK_FALSE(fs::exists(temp.path / "escaped.txt"));
  }
}

TEST_CASE("extract reads Unix permissions from zips made on Darwin") {
  test::TempDir temp;
  test::put(temp.path / "darwin.zip",
            make_zip({{"tool", "#!/bin/sh\necho tool\n", 0100755, false, 19},
                      {"data.txt", "data", 0100644, false, 19}}));
  REQUIRE(extract(temp.path / "darwin.zip", temp.path / "out").has_value());
  CHECK(is_executable(temp.path / "out" / "tool"));
  CHECK(lacks_executable_bit(temp.path / "out" / "data.txt"));

  test::put(temp.path / "link.zip", make_zip({{"link", "/etc", 0120777, false, 19}}));
  auto link = extract(temp.path / "link.zip", temp.path / "link-out");
  REQUIRE_FALSE(link.has_value());
  CHECK(link.error().message.find("symbolic link") != std::string::npos);
  CHECK_FALSE(fs::exists(temp.path / "link-out"));
}

TEST_CASE("extract never makes a zip entry writable by group or others") {
  test::TempDir temp;
  test::put(temp.path / "open.zip",
            make_zip({{"tool", "#!/bin/sh\n", 0100777}, {"data.txt", "data", 0100666}}));
  REQUIRE(extract(temp.path / "open.zip", temp.path / "out").has_value());
  for (const char* name : {"tool", "data.txt"}) {
    CAPTURE(name);
    const fs::perms perms = fs::status(temp.path / "out" / name).permissions();
#ifndef _WIN32 // Windows has no group or others: a file is read-only or not
    CHECK((perms & (fs::perms::group_write | fs::perms::others_write)) == fs::perms::none);
#endif
    CHECK((perms & fs::perms::owner_write) != fs::perms::none);
  }
  CHECK(is_executable(temp.path / "out" / "tool"));
}

TEST_CASE("extract fails for a damaged, missing or unknown archive") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";

  std::string damaged = make_zip({{"file.txt", std::string(1000, 'x')}});
  damaged[60] = 'y'; // inside the file's bytes: the checksum no longer matches
  test::put(temp.path / "damaged.zip", damaged);
  CHECK_FALSE(extract(temp.path / "damaged.zip", out).has_value());

  test::put(temp.path / "not-a-zip.zip", "this is not a zip archive");
  CHECK_FALSE(extract(temp.path / "not-a-zip.zip", out).has_value());

  test::put(temp.path / "not-a-tar.tar.gz", "this is not a tar archive");
  auto not_a_tar = extract(temp.path / "not-a-tar.tar.gz", out);
  REQUIRE_FALSE(not_a_tar.has_value());
  CHECK(not_a_tar.error().message.find('\n') == std::string::npos);

  auto missing = extract(temp.path / "missing.zip", out);
  REQUIRE_FALSE(missing.has_value());
  CHECK(missing.error().message.find((temp.path / "missing.zip").string()) != std::string::npos);

  test::put(temp.path / "archive.rar", "Rar!\x1a\x07\x01");
  auto unknown = extract(temp.path / "archive.rar", out);
  REQUIRE_FALSE(unknown.has_value());
  CHECK(unknown.error().message.find("unsupported") != std::string::npos);
  // Named as a zip and a tar, they are neither.
  for (const char* name : {"text.zip", "text.tar"}) {
    test::put(temp.path / name, "this is not an archive");
    auto text = extract(temp.path / name, out);
    REQUIRE_FALSE(text.has_value());
    CHECK(text.error().message.find("unsupported archive type") != std::string::npos);
  }
}

TEST_CASE("extract reads what an archive is from its content, not its name") {
  test::TempDir temp;
  // A NuGet package is a zip archive (webview's WebView2 SDK), and its URL names no file:
  // .../package/Microsoft.Web.WebView2/1.0.1150.38.
  const std::string zip = make_zip({{"build/native/include/WebView2.h", "// header\n", 0100644}});
  for (const char* name : {"sdk.nupkg", "1.0.1150.38", "archive", "named.tar.gz"}) {
    CAPTURE(name);
    test::put(temp.path / name, zip);
    CHECK(mud::archive_kind(temp.path / name) == mud::ArchiveKind::zip);
    const fs::path out = temp.path / "out" / name;
    REQUIRE(extract(temp.path / name, out).has_value());
    CHECK(test::get(out / "build" / "native" / "include" / "WebView2.h") == "// header\n");
  }

  // A tar archive, plain and compressed, under names that say nothing or the wrong thing.
  const fs::path source = temp.path / "source";
  test::put(source / "lib-1.0" / "README.txt", "read me\n");
  for (const auto& [name, flags] : {std::pair{"plain", "-cf"}, std::pair{"gzipped.zip", "-czf"},
                                    std::pair{"bzipped", "-cjf"}}) {
    CAPTURE(name);
    const fs::path archive = temp.path / name;
    auto packed = mud::capture(tar({flags, archive.string(), "lib-1.0"}, source));
    REQUIRE(packed.has_value());
    REQUIRE(packed->exit_code == 0);
    CHECK(mud::archive_kind(archive) == mud::ArchiveKind::tar);
    const fs::path out = temp.path / "unpacked" / name;
    REQUIRE(extract(archive, out).has_value());
    CHECK(test::get(out / "lib-1.0" / "README.txt") == "read me\n");
  }

  test::put(temp.path / "xz", std::string("\xfd" "7zXZ\0", 6) + "rest");
  test::put(temp.path / "zstd", std::string("\x28\xb5\x2f\xfd", 4) + "rest");
  test::put(temp.path / "short", "PK");
  CHECK(mud::archive_kind(temp.path / "xz") == mud::ArchiveKind::tar);
  CHECK(mud::archive_kind(temp.path / "zstd") == mud::ArchiveKind::tar);
  CHECK(mud::archive_kind(temp.path / "short") == mud::ArchiveKind::unknown);
  CHECK(mud::archive_kind(temp.path / "missing") == mud::ArchiveKind::unknown);
}

TEST_CASE("the size of a download is that of the last answer") {
  CHECK(mud::content_length("HTTP/2 302\r\ncontent-length: 7\r\nlocation: /x\r\n\r\n"
                            "HTTP/2 200\r\nContent-Length: 95000000\r\n\r\n") == 95000000);
  CHECK(mud::content_length("HTTP/2 302\r\ncontent-length: 7\r\n\r\nHTTP/2 200\r\n\r\n") == 0);
  CHECK(mud::content_length("") == 0);
}

TEST_CASE("a network that cannot be reached is told from other failures of curl and git") {
  for (const char* reason :
       {"curl: (6) Could not resolve host: github.com",
        "curl: (7) Failed to connect to 127.0.0.1 port 9 after 0 ms: Couldn't connect to server",
        "unable to access 'https://x/': Could not resolve host: x"}) {
    CHECK(mud::network_help(reason) ==
          "check the network connection; if you use a proxy, check HTTPS_PROXY too");
  }
  CHECK(mud::network_help("curl: (22) The requested URL returned error: 404") == "");
  // A container image without ca-certificates (debian:stable with curl alone).
  for (const char* reason :
       {"curl: (77) error setting certificate file: /etc/ssl/certs/ca-certificates.crt",
        "curl: (77) error adding trust anchors from file: /etc/ssl/certs/ca-certificates.crt",
        "unable to access 'https://x/': server certificate verification failed. CAfile: none "
        "CRLfile: none"}) {
    CHECK(mud::network_help(reason).find("ca-certificates") != std::string::npos);
  }
}

TEST_CASE("network_help says what to do when the server or a proxy says no") {
  // A network that shows its own certificate: OpenSSL's words in curl and git, GnuTLS's, and those of
  // Windows and of git there.
  for (const char* reason :
       {"curl: (60) SSL certificate problem: self-signed certificate in certificate chain",
        "unable to access 'https://x/': SSL certificate problem: self signed certificate in "
        "certificate chain",
        "unable to access 'https://x/': server certificate verification failed. CAfile: "
        "/etc/ssl/certs/ca-certificates.crt CRLfile: none",
        "unable to access 'https://x/': server verification failed: certificate signer not "
        "trusted. (CAfile: /etc/ssl/certs/ca-certificates.crt CRLfile: none)",
        "curl: (60) schannel: SEC_E_UNTRUSTED_ROOT (0x80090325) - The certificate chain was issued by "
        "an authority that is not trusted",
        "unable to access 'https://x/': SSL certificate OpenSSL verify result: unable to get local "
        "issuer certificate (20)"}) {
    CAPTURE(reason);
    const std::string help = mud::network_help(reason);
    if (test::on_windows) { // where curl reads the certificates of Windows alone
      CHECK(help.find("trusted root of Windows") != std::string::npos);
      CHECK(help.find("git config --global http.sslBackend schannel") != std::string::npos);
    } else {
      CHECK(help.find("CURL_CA_BUNDLE") != std::string::npos);
      CHECK(help.find("git config --global http.sslCAInfo <file>") != std::string::npos);
    }
  }
  CHECK(mud::network_help("curl: (22) The requested URL returned error: 429").find("later") !=
        std::string::npos);
  CHECK(mud::network_help("curl: (22) The requested URL returned error: 401").find("~/.netrc") !=
        std::string::npos);
  for (const char* reason : {"unable to access 'https://x/': The requested URL returned error: 403",
                             "unable to access 'https://x/': CONNECT tunnel failed, response 403"}) {
    CHECK(mud::network_help(reason).find("refuses") != std::string::npos);
  }
  for (const char* reason : {"curl: (22) The requested URL returned error: 407",
                             "curl: (56) CONNECT tunnel failed, response 407",
                             "unable to access 'https://x/': CONNECT tunnel failed, response 407"}) {
    CAPTURE(reason);
    CHECK(mud::network_help(reason).find("http://<name>:<password>@<proxy>:<port>") != std::string::npos);
  }
}

TEST_CASE("network_help knows a connection that broke off, in the words of every curl") {
  for (const char* reason :
       {"curl: (18) transfer closed with 430 bytes remaining to read",
        "curl: (18) end of response with 423 bytes missing",
        "curl: (28) Operation too slow. Less than 1 bytes/sec transferred the last 60 seconds",
        "curl: (56) Recv failure: Connection reset by peer", "fatal: early EOF",
        "curl: (16) Error in the HTTP2 framing layer",
        "RPC failed; curl 56 Recv failure: Connection was reset"}) {
    CAPTURE(reason);
    CHECK(mud::network_help(reason).find("broke off") != std::string::npos);
  }
  CHECK(mud::network_help("curl: (28) Failed to connect to host port 443: Connection timed out")
            .find("check the network connection; if") == 0);
  CHECK(mud::network_help("curl: (22) The requested URL returned error: 404") == "");
  CHECK(mud::network_help("curl: (47) Maximum (50) redirects followed") == "");
}
