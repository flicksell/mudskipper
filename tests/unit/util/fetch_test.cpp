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
using test::names_in;

namespace {

bool is_executable(const fs::path& file) {
  return (fs::status(file).permissions() & fs::perms::owner_exec) != fs::perms::none;
}

// --- A minimal zip writer, so the tests do not depend on a `zip` program being installed. ---

struct ZipEntry {
  std::string name;
  std::string content;
  unsigned unix_mode = 0100644; // file type and permissions, as stored by zip programs on Unix
  bool deflate = false;         // store the bytes as one uncompressed deflate block
};

std::uint32_t crc32(const std::string& bytes) {
  std::uint32_t crc = 0xffffffff;
  for (const char c : bytes) {
    crc ^= static_cast<unsigned char>(c);
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xedb88320 : 0);
    }
  }
  return ~crc;
}

void le16(std::string& out, std::uint32_t value) {
  out.push_back(static_cast<char>(value & 0xff));
  out.push_back(static_cast<char>((value >> 8) & 0xff));
}

void le32(std::string& out, std::uint32_t value) {
  le16(out, value & 0xffff);
  le16(out, value >> 16);
}

std::string make_zip(const std::vector<ZipEntry>& entries) {
  constexpr std::uint32_t dos_date = (46 << 9) | (1 << 5) | 1; // 2026-01-01
  std::string file;
  std::string directory;
  for (const ZipEntry& entry : entries) {
    std::string data = entry.content;
    if (entry.deflate) {
      // One final "stored" deflate block: header byte, length, inverted length, the bytes.
      data.clear();
      data.push_back('\x01');
      le16(data, static_cast<std::uint32_t>(entry.content.size()));
      le16(data, ~static_cast<std::uint32_t>(entry.content.size()) & 0xffff);
      data += entry.content;
    }
    const auto offset = static_cast<std::uint32_t>(file.size());
    const auto common = [&](std::string& out) {
      le16(out, 20);                    // version needed
      le16(out, 0);                     // flags
      le16(out, entry.deflate ? 8 : 0); // method
      le16(out, 0);                     // time
      le16(out, dos_date);
      le32(out, crc32(entry.content));
      le32(out, static_cast<std::uint32_t>(data.size()));
      le32(out, static_cast<std::uint32_t>(entry.content.size()));
      le16(out, static_cast<std::uint32_t>(entry.name.size()));
      le16(out, 0); // extra field length
    };

    le32(file, 0x04034b50); // local file header
    common(file);
    file += entry.name;
    file += data;

    le32(directory, 0x02014b50);    // central directory header
    le16(directory, (3 << 8) | 20); // made on Unix
    common(directory);
    le16(directory, 0); // comment length
    le16(directory, 0); // disk number
    le16(directory, 0); // internal attributes
    le32(directory, (entry.unix_mode << 16) | (entry.name.ends_with('/') ? 0x10 : 0));
    le32(directory, offset);
    directory += entry.name;
  }

  const auto directory_offset = static_cast<std::uint32_t>(file.size());
  file += directory;
  le32(file, 0x06054b50); // end of central directory
  le16(file, 0);
  le16(file, 0);
  le16(file, static_cast<std::uint32_t>(entries.size()));
  le16(file, static_cast<std::uint32_t>(entries.size()));
  le32(file, static_cast<std::uint32_t>(directory.size()));
  le32(file, directory_offset);
  le16(file, 0);
  return file;
}

// --- A minimal tar writer, for entries that the `tar` program refuses to create. ---

std::string octal(std::size_t value, int digits) {
  std::string text(static_cast<std::size_t>(digits), '0');
  for (auto digit = text.rbegin(); digit != text.rend(); ++digit, value /= 8) {
    *digit = static_cast<char>('0' + value % 8);
  }
  return text;
}

std::string make_tar(const std::string& name, const std::string& content) {
  std::string header(512, '\0');
  const auto field = [&](std::size_t offset, const std::string& text) {
    header.replace(offset, text.size(), text);
  };
  field(0, name.substr(0, 100)); // a longer name would need the prefix field
  field(100, "0000644");         // mode
  field(108, "0000000");         // owner
  field(116, "0000000");         // group
  field(124, octal(content.size(), 11));
  field(136, "00000000000"); // modification time
  field(148, "        ");    // the checksum counts as spaces while it is computed
  field(156, "0");           // a regular file
  field(257, "ustar");
  field(263, "00");
  std::size_t sum = 0;
  for (const char c : header) {
    sum += static_cast<unsigned char>(c);
  }
  header.replace(148, 7, octal(sum, 6) + '\0');

  std::string file = header + content;
  // Pad the entry to a whole block, then end the archive with two empty blocks.
  file.resize((file.size() + 511) / 512 * 512 + 1024, '\0');
  return file;
}

mud::Command tar(std::vector<std::string> args, const fs::path& cwd) {
  mud::Command command;
  command.program = "tar";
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
    auto result = mud::extract(archive, out);
    REQUIRE(result.has_value());
    CHECK(names_in(out) == std::vector<std::string>{"tool-1.0"});
    CHECK(test::get(out / "tool-1.0" / "README.txt") == "read me\n");
    CHECK(test::get(out / "tool-1.0" / "bin" / "tool") == "#!/bin/sh\necho tool\n");
    CHECK(test::get(out / "tool-1.0" / "share" / "deep" / "data.bin") == std::string(100000, 'd'));
    CHECK(is_executable(out / "tool-1.0" / "bin" / "tool"));
    CHECK_FALSE(is_executable(out / "tool-1.0" / "README.txt"));
  }
}

TEST_CASE("extract rejects tar entries that would escape the destination") {
  test::TempDir temp;
  const fs::path out = temp.path / "a" / "b" / "out";

  test::put(temp.path / "dotdot.tar", make_tar("../escaped.txt", "bad"));
  auto dotdot = mud::extract(temp.path / "dotdot.tar", out);
  REQUIRE_FALSE(dotdot.has_value());
  CHECK(dotdot.error().message.find("../escaped.txt") != std::string::npos);
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));

  test::put(temp.path / "nested.tar", make_tar("inside/../../escaped.txt", "bad"));
  CHECK_FALSE(mud::extract(temp.path / "nested.tar", out).has_value());
  CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));

  const fs::path absolute = temp.path / "absolute.txt"; // still inside this test's own folder
  test::put(temp.path / "absolute.tar", make_tar(absolute.string(), "bad"));
  auto rejected = mud::extract(temp.path / "absolute.tar", out);
  REQUIRE_FALSE(rejected.has_value());
  CHECK_FALSE(fs::exists(absolute));

  // The same writer with a harmless name unpacks, so the rejections above are about the names.
  test::put(temp.path / "fine.tar", make_tar("inside/fine.txt", "good"));
  REQUIRE(mud::extract(temp.path / "fine.tar", out).has_value());
  CHECK(test::get(out / "inside" / "fine.txt") == "good");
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
  auto result = mud::extract(temp.path / "tool.zip", out);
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
  CHECK_FALSE(is_executable(out / "tool-1.0" / "README.txt"));
  CHECK_FALSE(is_executable(out / "tool-1.0" / "lib" / "deep" / "data.bin"));

  // The unpacked program really runs.
  mud::Command tool;
  tool.program = out / "tool-1.0" / "bin" / "tool";
  auto ran = mud::capture(tool);
  REQUIRE(ran.has_value());
  CHECK(ran->out == "tool\n");
}

TEST_CASE("extract rejects zip entries that would escape the destination") {
  test::TempDir temp;
  const fs::path out = temp.path / "a" / "b" / "out";
  const fs::path absolute = temp.path / "absolute.txt"; // still inside this test's own folder

  const std::vector<std::string> bad_names = {"../escaped.txt", "inside/../../escaped.txt", "..",
                                              absolute.string()};
  for (const std::string& bad_name : bad_names) {
    CAPTURE(bad_name);
    test::put(temp.path / "bad.zip",
              make_zip({{"good.txt", "good"}, {bad_name, "bad"}, {"later.txt", "later"}}));
    auto result = mud::extract(temp.path / "bad.zip", out);
    REQUIRE_FALSE(result.has_value());
    CHECK(result.error().message.find((temp.path / "bad.zip").string()) != std::string::npos);
    CHECK(result.error().message.find('\n') == std::string::npos);
    CHECK_FALSE(fs::exists(temp.path / "a" / "b" / "escaped.txt"));
    CHECK_FALSE(fs::exists(temp.path / "a" / "escaped.txt"));
    CHECK_FALSE(fs::exists(absolute));
    CHECK_FALSE(fs::exists(out)); // nothing is unpacked from an archive with a bad entry
  }
}

TEST_CASE("extract rejects a symbolic link in a zip") {
  test::TempDir temp;
  test::put(temp.path / "link.zip", make_zip({{"good.txt", "good"}, {"link", "/etc", 0120777}}));
  auto result = mud::extract(temp.path / "link.zip", temp.path / "out");
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().message.find("link") != std::string::npos);
  CHECK_FALSE(fs::exists(temp.path / "out"));
}

TEST_CASE("extract fails for a damaged, missing or unknown archive") {
  test::TempDir temp;
  const fs::path out = temp.path / "out";

  std::string damaged = make_zip({{"file.txt", std::string(1000, 'x')}});
  damaged[60] = 'y'; // inside the file's bytes: the checksum no longer matches
  test::put(temp.path / "damaged.zip", damaged);
  CHECK_FALSE(mud::extract(temp.path / "damaged.zip", out).has_value());

  test::put(temp.path / "not-a-zip.zip", "this is not a zip archive");
  CHECK_FALSE(mud::extract(temp.path / "not-a-zip.zip", out).has_value());

  test::put(temp.path / "not-a-tar.tar.gz", "this is not a tar archive");
  auto not_a_tar = mud::extract(temp.path / "not-a-tar.tar.gz", out);
  REQUIRE_FALSE(not_a_tar.has_value());
  CHECK(not_a_tar.error().message.find('\n') == std::string::npos);

  auto missing = mud::extract(temp.path / "missing.zip", out);
  REQUIRE_FALSE(missing.has_value());
  CHECK(missing.error().message.find((temp.path / "missing.zip").string()) != std::string::npos);

  test::put(temp.path / "archive.rar", "whatever");
  auto unknown = mud::extract(temp.path / "archive.rar", out);
  REQUIRE_FALSE(unknown.has_value());
  CHECK(unknown.error().message.find("unsupported") != std::string::npos);
}
