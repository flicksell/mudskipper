// Downloading and unpacking archives. See docs/contracts/toolchain.md, "Managed tools".
#pragma once
#include <filesystem>
#include <string>
#include <string_view>

#include "util/result.hpp"

namespace mud {

// Downloads `url` to `dest` with the system `curl`. Follows redirects, fails on HTTP errors,
// writes to a temporary file beside `dest` and renames it into place on success.
Result<void> download(const std::string& url, const std::filesystem::path& dest);

// What an archive is, by its first bytes, whatever its name: a NuGet package (.nupkg) is a zip
// archive, and a download's URL often names no file at all.
enum class ArchiveKind { unknown, zip, tar };
ArchiveKind archive_kind(const std::filesystem::path& archive);

// Unpacks `archive` into `dest_dir` (created if missing). The kind is read from its content
// (archive_kind), never from its name:
//   tar, plain or compressed with gzip, bzip2, xz or zstd -> the system `tar`; on Windows
//           `cmake -E tar` when
//           `cmake` is given, because Windows' own tar reads entry names in the system's code
//           page (it is not given only where CMake itself is being installed)
//   zip -> in-process, because GNU tar on Linux cannot read zip. Unix permission bits stored
//           in the zip (notably the executable bit) are restored on macOS and Linux.
// Entries that archive_entry_problem refuses and symbolic links that lead outside `dest_dir`
// are an error. Nothing already in `dest_dir` is replaced, and a failure leaves nothing
// unpacked behind.
Result<void> extract(const std::filesystem::path& archive, const std::filesystem::path& dest_dir,
                     const std::filesystem::path& cmake = {});

// Why an archive entry is refused, said after its name ("would be written outside the
// destination"), or empty. The name is read as Windows reads a path, on every platform, so that
// an archive is refused everywhere or nowhere: `/` and `\` both separate parts, and a part
// ends without its trailing dots and spaces. Refused: an absolute path (`/x`, `\\server\x`),
// a zero byte, `:` anywhere (a drive, `C:x`, or a data stream, `file:stream`), a part `..`, a
// part of dots and spaces only other than `.` (`.. `, `...`), and a part named after a Windows
// device (`NUL`, `com1.txt`).
//
// `:` and device names are a hazard on Windows only and are ordinary names elsewhere (an
// archive with `aux.c` or `doc/Foo::Bar.3` is a working library on Linux and macOS), so they are
// refused only when `for_windows` is true: by default, when this program runs on Windows.
std::string archive_entry_problem(std::string_view entry_name,
                                  bool for_windows =
#ifdef _WIN32
                                      true
#else
                                      false
#endif
);

// Fails on the first symbolic link under `root` whose target is absolute or, followed through
// any other links, leads outside `root`. Links are not followed while walking. extract() checks
// the folder it unpacks into; a caller that then makes a folder inside it the root checks that
// folder too, as links are judged against where they finally are. `archive` names the archive
// in the error.
Result<void> check_links(const std::filesystem::path& archive, const std::filesystem::path& root);

} // namespace mud
