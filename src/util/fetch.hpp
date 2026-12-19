// Downloading and unpacking archives. See docs/contracts/toolchain.md, "Managed tools".
#pragma once
#include <filesystem>
#include <string>

#include "util/result.hpp"

namespace mud {

// Downloads `url` to `dest` with the system `curl`. Follows redirects, fails on HTTP errors,
// writes to a temporary file beside `dest` and renames it into place on success.
Result<void> download(const std::string& url, const std::filesystem::path& dest);

// Unpacks `archive` into `dest_dir` (created if missing).
//   .tar, .tar.gz, .tgz, .tar.xz, .tar.bz2 -> the system `tar`; on Windows `cmake -E tar` when
//           `cmake` is given, because Windows' own tar reads entry names in the system's code
//           page (it is not given only where CMake itself is being installed)
//   .zip -> in-process, because GNU tar on Linux cannot read zip. Unix permission bits stored
//           in the zip (notably the executable bit) are restored on macOS and Linux.
// Entries that would escape `dest_dir` (absolute paths, "..", symbolic links that lead outside
// it, entries written through such a link) are an error. Nothing already in `dest_dir` is
// replaced, and a failure leaves nothing unpacked behind.
Result<void> extract(const std::filesystem::path& archive, const std::filesystem::path& dest_dir,
                     const std::filesystem::path& cmake = {});

} // namespace mud
