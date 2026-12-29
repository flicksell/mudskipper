#include "util/untar.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#endif

#include "util/decompress.hpp"
#include "util/fetch.hpp"
#include "util/fs.hpp"
#include "util/process.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t block_size = 512;
// No system opens a longer path. Names and links are kept until the end.
constexpr std::size_t longest_name = 4096;

// How `._<name>` begins, in which macOS' tar packs the extended attributes of `<name>` and which
// it does not unpack as a file. Nor is it one here: it is no part of what was packed.
constexpr std::string_view apple_double("\x00\x05\x16\x07", 4);

// The fields of a header (POSIX.1-2017, pax, "ustar Interchange Format").
struct Field {
  std::size_t offset;
  std::size_t size;
};
constexpr Field name_field{0, 100};
constexpr Field mode_field{100, 8};
constexpr Field size_field{124, 12};
constexpr Field time_field{136, 12};
constexpr Field checksum_field{148, 8};
constexpr Field type_field{156, 1};
constexpr Field link_field{157, 100};
constexpr Field magic_field{257, 6};
constexpr Field prefix_field{345, 155};

struct Entry {
  std::string name;
  std::string link; // the target of a link
  char type = '0';
  unsigned mode = 0;
  std::uint64_t size = 0;
  std::int64_t time = 0;
};

// What an extended header (pax `x`, or GNU's `L` and `K`) says of the entry after it.
struct Extended {
  std::optional<std::string> name;
  std::optional<std::string> link;
  std::optional<std::uint64_t> size;
  std::optional<std::int64_t> time;
};

std::string_view raw(std::string_view header, Field field) {
  return header.substr(field.offset, field.size);
}

std::string text(std::string_view header, Field field) {
  const std::string_view value = raw(header, field);
  return std::string(value.substr(0, value.find('\0')));
}

// Octal digits, or GNU's base-256 for a number they cannot hold; nothing for anything else.
std::optional<std::int64_t> number(std::string_view header, Field field) {
  std::string_view value = raw(header, field);
  const auto first = static_cast<unsigned char>(value.front());
  if (first == 0x80 || first == 0xff) {
    const bool negative = first == 0xff;
    std::uint64_t bits = negative ? ~std::uint64_t{0} : 0;
    for (std::size_t i = 1; i < value.size(); ++i) {
      if (i + 8 < value.size() && static_cast<unsigned char>(value[i]) != (negative ? 0xff : 0)) {
        return std::nullopt;
      }
      bits = bits << 8 | static_cast<unsigned char>(value[i]);
    }
    return static_cast<std::int64_t>(bits);
  }
  value = value.substr(0, value.find('\0'));
  while (value.starts_with(' ')) {
    value.remove_prefix(1);
  }
  while (value.ends_with(' ')) {
    value.remove_suffix(1);
  }
  std::int64_t result = 0;
  if (value.empty()) {
    return result;
  }
  const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, 8);
  if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
    return std::nullopt;
  }
  return result;
}

bool checksum_right(std::string_view header) {
  const auto written = number(header, checksum_field);
  std::int64_t sum = 0;
  std::int64_t signed_sum = 0; // what some old programs wrote
  for (std::size_t i = 0; i < header.size(); ++i) {
    const bool own = i >= checksum_field.offset && i < checksum_field.offset + checksum_field.size;
    sum += own ? ' ' : static_cast<unsigned char>(header[i]);
    signed_sum += own ? ' ' : static_cast<signed char>(header[i]);
  }
  return written && (*written == sum || *written == signed_sum);
}

// The bytes of the archive, by whole amounts.
class Reader {
public:
  Reader(ByteStream& stream, UnpackMeter& meter) : stream_(stream), meter_(meter) {}

  // Fills `size` bytes. False when the archive ends before the first of them; an error when it
  // ends among them.
  Result<bool> exact(char* into, std::size_t size) {
    std::size_t have = 0;
    while (have < size) {
      auto got = stream_.read(into + have, size - have);
      if (!got) {
        return std::unexpected(got.error());
      }
      if (*got == 0) {
        if (have == 0) {
          return false;
        }
        return fail("it ends too early");
      }
      if (auto counted = meter_.add_bytes(*got); !counted) {
        return std::unexpected(counted.error());
      }
      have += *got;
    }
    return true;
  }

  // Hands `size` bytes to `use` and passes over what fills their last block.
  template <class Use>
  Result<void> content(std::uint64_t size, Use use) {
    std::uint64_t left = size;
    while (left > 0) {
      const auto part = static_cast<std::size_t>(std::min<std::uint64_t>(left, buffer_.size()));
      auto got = exact(buffer_.data(), part);
      if (!got) {
        return std::unexpected(got.error());
      }
      if (!*got) {
        return fail("it ends too early");
      }
      if (auto used = use(std::string_view(buffer_.data(), part)); !used) {
        return used;
      }
      left -= part;
    }
    const auto padding =
        static_cast<std::size_t>((block_size - size % block_size) % block_size);
    if (padding > 0) {
      auto got = exact(buffer_.data(), padding);
      if (!got) {
        return std::unexpected(got.error());
      }
    }
    return {};
  }

  Result<std::string> small(std::uint64_t size) {
    // A name or a list of attributes: no more than an archive has reason to hold.
    if (size > 1U << 20) {
      return fail("it has a header of " + std::to_string(size) + " bytes");
    }
    std::string out;
    auto read = content(size, [&](std::string_view part) -> Result<void> {
      out += part;
      return {};
    });
    if (!read) {
      return std::unexpected(read.error());
    }
    return out;
  }

private:
  ByteStream& stream_;
  UnpackMeter& meter_;
  std::array<char, 65536> buffer_{};
};

// The records of a pax header, `<length> <key>=<value>\n` each.
Result<void> read_pax(std::string_view records, Extended& extended) {
  while (!records.empty()) {
    std::size_t length = 0;
    const auto parsed = std::from_chars(records.data(), records.data() + records.size(), length);
    const auto digits = static_cast<std::size_t>(parsed.ptr - records.data());
    if (parsed.ec != std::errc{} || length > records.size() || length < digits + 3 ||
        records[digits] != ' ' || records[length - 1] != '\n') {
      return fail("it has a damaged extended header");
    }
    const std::string_view record = records.substr(digits + 1, length - digits - 2);
    records.remove_prefix(length);
    const std::size_t equals = record.find('=');
    if (equals == std::string_view::npos) {
      return fail("it has a damaged extended header");
    }
    const std::string_view key = record.substr(0, equals);
    const std::string_view value = record.substr(equals + 1);
    const auto whole = [&]<class Number>(Number& into) {
      // A time may have a fraction, which is left off.
      const std::string_view part = value.substr(0, value.find('.'));
      const auto read = std::from_chars(part.data(), part.data() + part.size(), into);
      return read.ec == std::errc{} && read.ptr == part.data() + part.size();
    };
    if (key == "path") {
      extended.name = std::string(value);
    } else if (key == "linkpath") {
      extended.link = std::string(value);
    } else if (key == "size") {
      std::uint64_t size = 0;
      if (!whole(size)) {
        return fail("it has a damaged extended header");
      }
      extended.size = size;
    } else if (key == "mtime") {
      std::int64_t time = 0;
      if (whole(time)) {
        extended.time = time;
      }
    } else if (key.starts_with("GNU.sparse.")) {
      return fail("it holds a sparse file, which is not supported");
    }
  }
  return {};
}

// Where `name`, which archive_entry_problem accepts, is below the folder unpacked into, or an
// empty path for that folder itself. Nothing when it cannot be a path here: on Windows, a name
// that is not UTF-8.
std::optional<fs::path> path_of(std::string name) {
#ifdef _WIN32
  // What Windows allows in no name is written as `_`, as other programs that unpack there do.
  for (char& c : name) {
    if (std::string_view("<>\"|?*").find(c) != std::string_view::npos ||
        static_cast<unsigned char>(c) < 0x20) {
      c = '_';
    }
  }
#endif
  try {
    fs::path clean;
    for (const fs::path& part : fs::path(name)) {
      if (!part.empty() && part != ".") {
        clean /= part;
      }
    }
    return clean;
  } catch (const std::system_error&) {
    return std::nullopt;
  }
}

void set_time(const fs::path& file, std::int64_t seconds) {
  // A time the file system cannot hold is no reason to refuse the archive.
#ifdef _WIN32
  // Windows counts from 1601, in units of 100 nanoseconds.
  constexpr std::int64_t from_1601_to_1970 = 11644473600;
  constexpr std::int64_t most = 1LL << 38;
  std::error_code ignored;
  if (seconds > -from_1601_to_1970 && seconds < most) {
    using Duration = fs::file_time_type::duration;
    fs::last_write_time(file,
                        fs::file_time_type(std::chrono::duration_cast<Duration>(
                            std::chrono::seconds(seconds + from_1601_to_1970))),
                        ignored);
  }
#else
  timespec times[2] = {};
  times[0].tv_sec = static_cast<time_t>(seconds);
  times[1].tv_sec = static_cast<time_t>(seconds);
  (void)::utimensat(AT_FDCWD, file.c_str(), times, AT_SYMLINK_NOFOLLOW);
#endif
}

class Unpacker {
public:
  Unpacker(fs::path root, UnpackMeter& meter) : root_(std::move(root)), meter_(meter) {}

  Result<void> add(const Entry& entry, Reader& reader) {
    if (auto counted = meter_.add_entry(); !counted) {
      return counted;
    }
    for (const std::string* name : {&entry.name, &entry.link}) {
      if (name->size() > longest_name) {
        return fail("it has a name of " + std::to_string(name->size()) + " bytes");
      }
    }
    if (const std::string problem = archive_entry_problem(entry.name); !problem.empty()) {
      return refused(entry.name, problem);
    }
    const auto path = path_of(entry.name);
    if (!path) {
      return refused(entry.name, "has a name that is not UTF-8");
    }
    // Old archives mark a folder only by the `/` that ends its name.
    const bool file = entry.type == '0' || entry.type == '\0' || entry.type == '7';
    if (entry.type == '5' || (file && entry.name.ends_with('/'))) {
      links_.erase(*path);
      if (auto made = make_folder(entry.name, *path); !made) {
        return made;
      }
      return skip(entry, reader);
    }
    if (entry.type != '1' && entry.type != '2' && !file) {
      return refused(entry.name, entry.type == '3' || entry.type == '4' ? "is a device"
                                 : entry.type == '6'                   ? "is a named pipe"
                                 : entry.type == 'S'
                                     ? "is a sparse file, which is not supported"
                                     : "is of a kind that is not supported");
    }
    if (path->empty()) {
      return refused(entry.name, "has no name");
    }
    if (auto made = make_folder(entry.name, path->parent_path()); !made) {
      return made;
    }
    if (entry.type == '1') {
      if (auto copied = copy_linked(entry, *path); !copied) {
        return copied;
      }
      return skip(entry, reader); // some programs store the content again
    }
    // The last entry of a name is the one that counts.
    links_.erase(*path);
    if (entry.type == '2') {
      std::error_code error;
      if (fs::remove(root_ / *path, error); error) {
        return refused(entry.name, "cannot be written: " + os_message(error));
      }
      links_[*path] = Link{entry.name, entry.link};
      return skip(entry, reader);
    }
    return write_file(entry, *path, reader);
  }

  // Makes the symbolic links. Nothing is written after them.
  Result<void> finish() {
    for (const auto& [path, link] : links_) {
      const fs::path at = root_ / path;
      std::error_code error;
      if (fs::exists(fs::symlink_status(at, error))) {
        return refused(link.name, "is a symbolic link that other entries would be written through");
      }
      std::optional<fs::path> target;
      try {
        target = fs::path(link.target);
      } catch (const std::system_error&) {
        return refused(link.name, "is a symbolic link to a name that is not UTF-8");
      }
      const fs::path leads = (path.parent_path() / *target).lexically_normal();
      if (link.target.empty() || target->has_root_path() || *leads.begin() == "..") {
        return refused(link.name,
                       "is a symbolic link to " + link.target + ", outside the destination");
      }
#ifdef _WIN32
      target->make_preferred();
      if (fs::is_directory(root_ / leads, error)) {
        fs::create_directory_symlink(*target, at, error);
      } else {
        fs::create_symlink(*target, at, error);
      }
      if (error && error.value() == 1314) { // ERROR_PRIVILEGE_NOT_HELD: it is left out
        error.clear();
      }
#else
      fs::create_symlink(*target, at, error);
#endif
      if (error) {
        return refused(link.name, "cannot be written: " + os_message(error));
      }
    }
    return {};
  }

private:
  struct Link {
    std::string name; // the entry's, as the archive has it
    std::string target;
  };

  static std::unexpected<Error> refused(const std::string& name, const std::string& why) {
    return fail("entry " + name + " " + why);
  }

  static Result<void> skip(const Entry& entry, Reader& reader) {
    return reader.content(entry.size, [](std::string_view) -> Result<void> { return {}; });
  }

  Result<void> make_folder(const std::string& name, const fs::path& path) {
    std::error_code error;
    fs::create_directories(root_ / path, error);
    if (error) {
      return refused(name, "cannot be written: " + os_message(error));
    }
    return {};
  }

  Result<void> write_file(const Entry& entry, const fs::path& path, Reader& reader) {
    const fs::path at = root_ / path;
    std::optional<NoStarts> no_starts;
    if ((entry.mode & 0111) != 0) {
      no_starts.emplace(); // a program: it may be run as soon as it is unpacked
    }
    errno = 0;
    std::ofstream out(at, std::ios::binary | std::ios::trunc);
    bool attributes = false;
    std::string_view name = entry.name;
    name.remove_prefix(name.rfind('/') + 1); // 0 when there is none
    auto read = reader.content(entry.size, [&](std::string_view part) -> Result<void> {
      attributes = attributes || (name.starts_with("._") && part.starts_with(apple_double));
      out.write(part.data(), static_cast<std::streamsize>(part.size()));
      return {};
    });
    out.close();
    const int why = errno; // the system's reason, when the stream has failed
    if (!read) {
      return read;
    }
    if (!out) {
      return refused(entry.name, "cannot be written to " + at.string() +
                                     (why == 0 ? "" : ": " + std::generic_category().message(why)));
    }
    if (attributes) {
      std::error_code error;
      if (fs::remove(at, error); error) {
        return refused(entry.name, "cannot be removed: " + os_message(error));
      }
      return {};
    }
#ifndef _WIN32
    std::error_code error;
    fs::permissions(at, static_cast<fs::perms>((entry.mode & 0755) | 0600), error);
    if (error) {
      return refused(entry.name, "cannot be given its permissions: " + os_message(error));
    }
#endif
    set_time(at, entry.time);
    return {};
  }

  // A hard link becomes a file of its own with the same content: nothing else can then change
  // with it, and it can lead nowhere.
  Result<void> copy_linked(const Entry& entry, const fs::path& path) {
    const std::string to = "is a hard link to " + entry.link;
    if (!archive_entry_problem(entry.link).empty()) {
      return refused(entry.name, to + ", outside the destination");
    }
    const auto target = path_of(entry.link);
    if (!target || target->empty()) {
      return refused(entry.name, to + ", which is no file of the archive");
    }
    if (*target == path) {
      return {};
    }
    if (const auto link = links_.find(*target); link != links_.end()) {
      // A second name of a symbolic link.
      Link same{entry.name, link->second.target};
      links_[path] = std::move(same);
      return {};
    }
    std::error_code error;
    if (!fs::is_regular_file(fs::symlink_status(root_ / *target, error))) {
      return refused(entry.name, to + ", which is no file before it in the archive");
    }
    if (fs::equivalent(root_ / *target, root_ / path, error) && !error) {
      return {}; // the same name in another case
    }
    const std::uintmax_t size = fs::file_size(root_ / *target, error);
    if (error) {
      return refused(entry.name, "cannot be read: " + os_message(error));
    }
    if (auto counted = meter_.add_bytes(size); !counted) {
      return counted;
    }
    links_.erase(path);
    fs::copy_file(root_ / *target, root_ / path, fs::copy_options::overwrite_existing, error);
    if (error) {
      return refused(entry.name, "cannot be written: " + os_message(error));
    }
    set_time(root_ / path, entry.time);
    return {};
  }

  fs::path root_;
  UnpackMeter& meter_;
  std::map<fs::path, Link> links_; // the symbolic links to make at the end, by where they go
};

} // namespace

Result<void> untar(const fs::path& archive, const fs::path& root, const UnpackLimits& limits) {
  auto stream = open_decompressed(archive);
  if (!stream) {
    return std::unexpected(stream.error());
  }
  std::error_code unreadable;
  const std::uintmax_t archive_size = fs::file_size(archive, unreadable);
  if (unreadable) {
    return fail("its size cannot be read: " + os_message(unreadable));
  }
  UnpackMeter meter(archive_size, limits);
  Reader reader(**stream, meter);
  Unpacker unpacker(root, meter);
  Extended extended;
  while (true) {
    std::string header(block_size, '\0');
    auto more = reader.exact(header.data(), header.size());
    if (!more) {
      return std::unexpected(more.error());
    }
    if (!*more || std::ranges::all_of(header, [](char c) { return c == '\0'; })) {
      break; // the end is an empty block, or missing
    }
    if (!checksum_right(header)) {
      return fail("it is not a tar archive, or damaged");
    }
    const auto size = number(header, size_field);
    const auto mode = number(header, mode_field);
    const auto time = number(header, time_field);
    if (!size || *size < 0) {
      return fail("it is damaged: an entry has no size");
    }
    Entry entry;
    entry.type = raw(header, type_field).front();
    entry.size = static_cast<std::uint64_t>(*size);

    if (entry.type == 'x' || entry.type == 'L' || entry.type == 'K') {
      auto said = reader.small(entry.size);
      if (!said) {
        return std::unexpected(said.error());
      }
      if (entry.type == 'x') {
        if (auto read = read_pax(*said, extended); !read) {
          return read;
        }
      } else {
        (entry.type == 'L' ? extended.name : extended.link) = said->substr(0, said->find('\0'));
      }
      continue;
    }
    if (entry.type == 'g' || entry.type == 'V') {
      // What holds for every entry (git writes the commit there), and a volume's label: neither
      // names a file.
      if (auto passed = reader.content(entry.size,
                                       [](std::string_view) -> Result<void> { return {}; });
          !passed) {
        return passed;
      }
      continue;
    }

    entry.name = text(header, name_field);
    // The old GNU format ends the magic with a space and keeps other things in `prefix`.
    if (raw(header, magic_field) == std::string_view("ustar\0", 6)) {
      if (const std::string prefix = text(header, prefix_field); !prefix.empty()) {
        entry.name = prefix + "/" + entry.name;
      }
    }
    entry.link = text(header, link_field);
    entry.mode = static_cast<unsigned>(mode.value_or(0644));
    entry.time = extended.time.value_or(time.value_or(0));
    if (extended.name) {
      entry.name = std::move(*extended.name);
    }
    if (extended.link) {
      entry.link = std::move(*extended.link);
    }
    if (extended.size) {
      entry.size = *extended.size;
    }
    // A folder and a symbolic link have no content, whatever size is written there. A hard link
    // has some only when an extended header says how much: else the size is its target's.
    if (entry.type == '2' || entry.type == '5' || (entry.type == '1' && !extended.size)) {
      entry.size = 0;
    }
    extended = {};
    if (auto added = unpacker.add(entry, reader); !added) {
      return added;
    }
  }
  // To the end, where compressed data has its checksum.
  std::array<char, block_size> rest{};
  while (true) {
    auto got = (*stream)->read(rest.data(), rest.size());
    if (!got) {
      return std::unexpected(got.error());
    }
    if (*got == 0) {
      break;
    }
    if (auto counted = meter.add_bytes(*got); !counted) {
      return counted;
    }
  }
  return unpacker.finish();
}

} // namespace mud
