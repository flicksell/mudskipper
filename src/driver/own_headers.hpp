// The help for `#include <x.h>` of a header that is in src/ (docs/contracts/manifest.md, "Include
// directories").
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "driver/driver.hpp"

namespace mud {

// Empty when none of `missing`, what the compiler did not find, is in src/ of one of `folders`, those
// of the packages that are built.
std::string own_header_help(const std::vector<MissingFile>& missing,
                            const std::vector<std::filesystem::path>& folders);

} // namespace mud
