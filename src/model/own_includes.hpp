// `#include <x.h>` for a header in the project's own src/ or tests/ (docs/contracts/manifest.md,
// "Include directories").
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "model/package.hpp"

namespace mud {

// Fills in `angled` and `hiding` of the package. `files`: those of the package, sorted. `read` gives a
// file's text.
void find_own_includes(Package& package, const std::vector<std::string>& files,
                       const std::function<std::string(const std::string&)>& read);

// Those of `files`, each in src/ or tests/ itself, that are called as a header of some system.
std::vector<std::string> named_as_the_systems(const std::vector<std::string>& files);

// The warning for what was found in the packages of one build, each with its folder ("." for the
// project's own); empty when there is none.
std::string own_includes_warning(const std::vector<std::pair<std::string, const Package*>>& packages);

} // namespace mud
