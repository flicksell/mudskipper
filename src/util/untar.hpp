// Unpacking a tar archive in this process, so that nothing an archive says can write outside the
// folder it is unpacked into. Used by util/fetch.hpp. See docs/contracts/store.md, "Sources".
#pragma once
#include <cstddef>
#include <filesystem>
#include <map>
#include <string>

#include "util/result.hpp"
#include "util/unpack_limits.hpp"

namespace mud {

// No system opens a longer path. Names and the targets of links are kept until the end.
inline constexpr std::size_t longest_archive_name = 4096;

// A symbolic link of an archive.
struct ArchiveLink {
  std::string name; // the entry's, as the archive has it
  std::string target;
};
using ArchiveLinks = std::map<std::filesystem::path, ArchiveLink>; // by where they go

// Makes the symbolic links of an archive in `root`, where everything else of it is written, the
// folders they go in too: nothing may be written after them. Refused: one that leads outside
// `root`, and one with the name of something else there. On Windows one that this user may not make
// is left out.
Result<void> make_archive_links(const std::filesystem::path& root, const ArchiveLinks& links);

// Unpacks the tar archive `archive`, plain or compressed (util/decompress.hpp), into `root`, a
// new empty folder that only this process writes to.
//
// Folders and files are made first, in a tree that holds no link at all, so no entry can be
// written through one. A hard link is a copy of the file it names, which must be an entry before
// it. Symbolic links are made last, once nothing more is written; on Windows one that this user
// may not make is left out. Refused: a name archive_entry_problem refuses, a link that leads
// outside `root`, a device, a pipe, and an entry of a kind this does not know how to write.
//
// Read: the old, ustar, GNU (long names) and pax formats. Files keep their time and whether they
// are executable; group and others never get write permission. Everything read is counted against
// `limits`, whether it is written or not, and every copy a hard link becomes. Errors name no
// archive.
Result<void> untar(const std::filesystem::path& archive, const std::filesystem::path& root,
                   const UnpackLimits& limits);

} // namespace mud
