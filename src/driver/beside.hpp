// Files beside the programs (docs/contracts/manifest.md, "Files beside a program").
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "model/package.hpp"
#include "util/result.hpp"

namespace mud {

struct BesideFile {
  std::filesystem::path from; // absolute
  std::string source;         // from the package's folder: "data/assets/sounds/a.wav"
  std::string place;          // from the program's: "assets/sounds/a.wav"
};
// What `files` of `program`, of the package in `folder`, puts beside it: a file, or every file of a
// folder but the hidden ones, those of links in it by what these lead to.
std::vector<BesideFile> files_beside(const Target& program, const std::filesystem::path& folder);

// A package of a build, with the folder that it is in.
struct PackageFolder {
  const Package* package;
  std::filesystem::path folder;
};
// Copies what is new, or edited since it was last copied, to the programs of `packages`, all those of the
// build, and takes away what it copied and is no longer named. What a program changes there itself
// stays until the file is edited in the project. What was copied is written down in `build_dir`.
Result<void> place_files(const std::vector<PackageFolder>& packages,
                         const std::filesystem::path& build_dir);

} // namespace mud
