#include "doctest/doctest.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "test_support.hpp"
#include "util/fetch.hpp"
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

// On Windows tar archives are unpacked with `cmake -E tar` (util/fetch.hpp): the CMake on PATH.
mud::Result<void> extract(const fs::path& archive, const fs::path& dest_dir) {
  static const fs::path cmake = mud::find_program("cmake").value_or(fs::path());
  return mud::extract(archive, dest_dir, cmake);
}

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
};

std::string make_tar(const std::vector<TarEntry>& entries) {
  std::string file;
  for (const TarEntry& entry : entries) {
    std::string header(512, '\0');
    const auto field = [&](std::size_t offset, const std::string& text) {
      header.replace(offset, text.size(), text);
    };
    field(0, entry.name.substr(0, 100)); // a longer name would need the prefix field
    field(100, entry.type == '0' ? "0000644" : entry.type == '5' ? "0000755" : "0000777");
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

TEST_CASE("extract unpacks a .tar.gz with the system tar") {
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

  // Nothing is written through a link, whether tar refuses it or the check afterwards does.
  test::put(temp.path / "through.tar",
            make_tar({{"link", "", '2', "../outside"}, {"link/written.txt", "bad"}}));
  auto through = extract(temp.path / "through.tar", out);
  REQUIRE_FALSE(through.has_value());
  CHECK(through.error().message.find("Error exit delayed") == std::string::npos);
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

TEST_CASE("extract does not hard-link to a file outside the destination") {
  test::TempDir temp;
  const fs::path outside = temp.path / "a" / "b" / "outside.txt";
  test::put(outside, "outside");
  const fs::path out = temp.path / "a" / "b" / "out";

  for (const std::string& target : {std::string("../outside.txt"), outside.string()}) {
    CAPTURE(target);
    test::put(temp.path / "hard.tar", make_tar({{"hard", "", '1', target}}));
    auto result = extract(temp.path / "hard.tar", out);
    // Refused, or made into something that does not share the outside file.
    CHECK(fs::hard_link_count(outside) == 1);
    CHECK(test::get(outside) == "outside");
    if (result.has_value()) {
      fs::remove_all(out);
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

TEST_CASE("extract reports tar's first line of error, without a full stop") {
  test::TempDir temp;
  // gzip's magic, then nothing gzip can read: tar's to judge.
  test::put(temp.path / "not-a-tar.tar.gz", std::string("\x1f\x8b", 2) + "this is not gzip");
  auto result = extract(temp.path / "not-a-tar.tar.gz", temp.path / "out");
  REQUIRE_FALSE(result.has_value());
  const std::string& message = result.error().message;
  CHECK(message.find('\n') == std::string::npos);
  CHECK_FALSE(message.ends_with("."));
  CHECK(message.find("previous errors") == std::string::npos);
  CHECK(message.find("exit code") == std::string::npos); // tar's own words, not a fallback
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

TEST_CASE("extract rejects a symbolic link in a zip") {
  test::TempDir temp;
  test::put(temp.path / "link.zip", make_zip({{"good.txt", "good"}, {"link", "/etc", 0120777}}));
  auto result = extract(temp.path / "link.zip", temp.path / "out");
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().message.find("link") != std::string::npos);
  CHECK_FALSE(fs::exists(temp.path / "out"));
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
