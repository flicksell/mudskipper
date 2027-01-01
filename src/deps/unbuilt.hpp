// The libraries of mud.toml that mud does not build: how each is to be found, what was found of it,
// and what is said about it. Rules: docs/contracts/manifest.md, "Libraries that `mud` does not
// build". What finds them is src/gen/mud-machine.cmake.
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "deps/deps.hpp"
#include "gen/gen.hpp"
#include "index/index.hpp"
#include "manifest/manifest.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

// The version of `name` that mud could build in place of the one it does not, for `system`; empty
// when the index has none.
std::string version_to_build(const Index& index, std::string_view name, std::string_view system);

// `library` as mud-deps.cmake asks for it: with the names the index has for it, where mud.toml gives
// none. An error (exit_usage) when neither says how it is found. Pure.
Result<UnbuiltLink> plan_unbuilt(const Unbuilt& library, const Index& index,
                                 const std::vector<Installs>& installs);

// All that `manifest` has for this system, by name. Of a prebuilt one the files that `profile` links
// are looked for, relative to `project_root`. Errors for one that is not there (exit_failure).
Result<std::vector<UnbuiltLink>> unbuilt_links(const Manifest& manifest,
                                               const std::filesystem::path& project_root,
                                               ProfileName profile);

// An error (exit_usage) when one of `libraries` would be answered by a package of the build, under
// whatever name mud.toml has it: a program would then have mud's copy where mud.toml says this
// machine's, or both.
Result<void> check_one_source(const std::vector<UnbuiltLink>& libraries,
                              const std::vector<ResolvedPackage>& packages);

// A library that the last configure found.
struct FoundUnbuilt {
  enum class Origin { platform, machine, prebuilt };
  std::string name;
  Origin origin = Origin::machine;
  std::string version; // as the package or module says it; may be empty
  std::string folder;  // of its library or headers; of a prebuilt one, the entry's `path`. May be empty
  std::vector<std::string> files;
};
std::vector<FoundUnbuilt> read_found_unbuilt(const std::filesystem::path& hook_dir);

// A DLL in each folder that holds those of the libraries `found` on this machine: beside the `.lib`
// file or above it, or in `bin` there (`C:/Program Files/OpenSSL/bin` for its `lib/VC/x64/MD`).
std::vector<std::filesystem::path> machine_dlls(const std::vector<FoundUnbuilt>& found);

// Why the last configure stopped, when it was one of these libraries.
std::optional<Error> read_unbuilt_error(const std::filesystem::path& hook_dir,
                                        const Manifest& manifest, Os os,
                                        std::string_view os_release);
// The same for the text of that file. `buildable`: version_to_build.
Error unbuilt_error(std::string_view text, const std::string& buildable, Os os,
                    std::string_view os_release);

// How `mud add <name>` is offered for a library that mud could build.
std::string build_instead(std::string_view name);

// The help for a name that is to come from the machine and that nothing says how to find.
std::string how_to_find_help(std::string_view name);

} // namespace mud
