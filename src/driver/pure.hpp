// The step from a CMake project to none (docs/contracts/pure.md): what `mud init --pure` and
// `mud compare` do. Each configures the project, and neither compiles it.
#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "driver/compare.hpp"
#include "driver/driver.hpp"
#include "driver/pure_writer.hpp"
#include "util/result.hpp"

namespace mud {

// Writes mud.pure.toml, and build.pure.cmake when there is anything for it, for the CMake project
// in `project_root`. `name` is its package's when it has no mud.toml. An error when there is a
// mud.pure.toml already.
Result<PureFiles> draft_pure(const std::filesystem::path& project_root, const std::string& name);

// Configures the project from its CMake files and from mud.pure.toml, and compares the two.
Result<Comparison> compare_pure(const std::filesystem::path& project_root, ProfileName profile,
                                std::optional<int> jobs = {});

// What the reply of a CMake before 4.2 leaves out of `build` (BuildDescription::has_links), as far as
// the commands of the CMake files say it: what each target links, and the include folders that a
// library gives to its users.
void complete_description(BuildDescription& build, const std::vector<ScriptCommand>& commands);

// The tables of dependencies in the text of a mud.toml, word for word.
std::string dependency_tables(std::string_view manifest);
// "1.2" as a package has it: "1.2.0". Empty when it is none.
std::string package_version(std::string_view version);

} // namespace mud
