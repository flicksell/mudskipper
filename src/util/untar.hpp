// Unpacking a tar archive in this process, so that nothing an archive says can write outside the
// folder it is unpacked into. Used by util/fetch.hpp. See docs/contracts/store.md, "Sources".
#pragma once
#include <filesystem>

#include "util/result.hpp"
#include "util/unpack_limits.hpp"

namespace mud {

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
