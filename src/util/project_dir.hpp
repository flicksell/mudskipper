// The project's own folder, .mud. See docs/contracts/generated-cmake.md, "The .mud folder".
//
// mud uses a .mud only when it made it, on this machine and for this folder; what is in it is a
// cache, never an input. A project that is cloned or unpacked can bring a .mud of its own, whose
// files would decide what a build runs and whose links would lead mud's writes out of the project.
#pragma once
#include <filesystem>

#include "util/filelock.hpp"
#include "util/result.hpp"

namespace mud {

// Takes the project lock (store.md, "Locks") and makes .mud ready: creates it when missing, and
// starts it again when this mud did not make it here. Every command that writes in the project
// does this before it reads or writes anything in .mud. Fails when a link is where mud works in
// it, and when git tracks files in it.
Result<FileLock> lock_project(const std::filesystem::path& project_root);

// Whether .mud is there and mud made it here, for the commands that only read it: they take a .mud
// that is not mud's for a missing one. Changes nothing. Fails as lock_project does.
Result<bool> own_project_dir(const std::filesystem::path& project_root);

} // namespace mud
