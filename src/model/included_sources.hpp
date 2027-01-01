// Tests that include a source file of the library, as in `#include "../src/parser.c"`, to reach what
// it keeps to itself (docs/contracts/manifest.md, "What links what").
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "model/package.hpp"

namespace mud {

// Sets `links_whole` of each test: not where one of its sources, or a header in the folder of one of
// them, includes a source of the static library. `files`: those of the package, sorted. `read` gives a
// file's text, and is asked once for each.
void find_included_sources(Package& package, const std::vector<std::string>& files,
                           const std::function<std::string(const std::string&)>& read);

} // namespace mud
