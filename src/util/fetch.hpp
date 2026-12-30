// Downloading and unpacking archives. See docs/contracts/toolchain.md, "Managed tools".
#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "util/process.hpp"
#include "util/result.hpp"
#include "util/unpack_limits.hpp"

namespace mud {

// Downloads `url` to `dest` with the system `curl`. Follows redirects, fails on HTTP errors,
// writes to a temporary file beside `dest` and renames it into place on success.
Result<void> download(const std::string& url, const std::filesystem::path& dest);

// The size of what curl downloads, from the headers of its answers: the last one's, after the
// redirects. 0 when it does not say.
std::uintmax_t content_length(std::string_view headers);

// Runs `curl`, a command of it, like capture(). On Windows a second time when only the list of revoked
// certificates could not be had.
Result<Captured> capture_curl(Command curl);

// What to do about `reason`, a failure curl or git gives, when it is that the network cannot be
// reached, that this machine has no certificates to check a server with (a container image
// without `ca-certificates`) or does not trust the one it got, that a proxy asks for a password, or
// that the server or a proxy refuses; else empty.
std::string network_help(std::string_view reason);

// What an archive is, by its first bytes, whatever its name: a NuGet package (.nupkg) is a zip
// archive, and a download's URL often names no file at all.
enum class ArchiveKind { unknown, zip, tar };
ArchiveKind archive_kind(const std::filesystem::path& archive);

// Unpacks `archive` into `dest_dir` (created if missing), in this process: tar, plain or
// compressed with gzip, bzip2, xz or zstd (util/untar.hpp), and zip. The kind is read from its
// content (archive_kind), never from its name. Unix permission bits stored in the archive
// (notably the executable bit) are restored on macOS and Linux.
//
// Everything is unpacked into a new folder beside `dest_dir` and checked there (check_unpacked)
// before it is moved into place. Entries that archive_entry_problem refuses and links that lead
// outside are an error, and so is an archive that goes beyond `limits`. Nothing already in
// `dest_dir` is replaced, and a failure leaves nothing unpacked behind.
Result<void> extract(const std::filesystem::path& archive, const std::filesystem::path& dest_dir,
                     const UnpackLimits& limits = unpack_limits());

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

// Fails on the first entry under `root` that is neither a file, a folder nor a symbolic link, and
// on the first link whose target is absolute or, followed through any other links, leads outside
// `root`. Links are not followed while walking. extract() checks the folder it unpacks into; a
// caller that then makes a folder inside it the root checks that folder too, as links are judged
// against where they finally are. `archive` names the archive in the error.
Result<void> check_unpacked(const std::filesystem::path& archive,
                            const std::filesystem::path& root);

} // namespace mud
