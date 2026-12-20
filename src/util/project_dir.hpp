// The project's own folder, .mud. See docs/contracts/generated-cmake.md, "Files in the project".
#pragma once
#include <filesystem>

#include "util/filelock.hpp"
#include "util/result.hpp"

namespace mud {

// Makes .mud ready for mud to write and delete in: creates it when missing, and fails, naming
// the link, when .mud or any path mud makes or deletes in it is a symbolic link (on Windows
// also a junction) or of the wrong kind. A link is never followed and never removed here: a
// cloned project could otherwise point mud at a folder outside it. Warns when git tracks files
// under .mud, which then come from the repository and not from mud.
Result<void> prepare_project_dir(const std::filesystem::path& project_root);

// prepare_project_dir, then the project lock (store.md, "Locks"). Every command that writes in
// the project takes it before it does.
Result<FileLock> lock_project(const std::filesystem::path& project_root);

} // namespace mud
