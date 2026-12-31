// `mud install`: what the generated rules need to know of a package's dependencies, and the run of
// the rules. Rules: docs/contracts/install.md.
#pragma once
#include <filesystem>
#include <string>
#include <vector>

#include "deps/deps.hpp"
#include "driver/driver.hpp"
#include "gen/install.hpp"
#include "manifest/workspace.hpp"
#include "model/package.hpp"
#include "util/result.hpp"

namespace mud {

// The shared libraries of `graph` that go along with a package that depends on `roots`: those of
// all that these need, each with the links beside it that lead to it.
std::vector<std::filesystem::path> shared_with_links(const Graph& graph,
                                                     const std::vector<std::string>& roots);

// How the users of a library find `package`, a dependency of it.
InstallDependency install_dependency(const ResolvedPackage& package);

// The same of one that mud does not build.
InstallDependency install_dependency(const UnbuiltLink& library);

// What is installed of `package`, whose files are in `folder`. In a workspace `workspace` is it and
// `member` the package's entry there; else both are null.
InstallData install_data(const Package& package, const std::filesystem::path& folder,
                         const Graph& graph, const Workspace* workspace, const Member* member,
                         const std::vector<Package>& members, ProfileName profile);

// The files of the package in `folder` that are installed as they are, as text for the input hash:
// a new header is one more to install.
std::string install_inputs(const Package& package, const std::filesystem::path& folder);

} // namespace mud
