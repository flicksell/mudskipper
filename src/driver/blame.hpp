// The way back from a library that a build does not go on with: wrapped.md, "When a library that
// was moved does not fit".
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

// A package a build took from the store: its entry, and what it was built against.
struct StorePackage {
  std::string name;
  std::filesystem::path prefix;
  std::vector<std::string> deps;
  bool static_only = false; // EntryMeta's
};

// What is known of a build that failed, besides its error.
struct Failure {
  std::string output; // of the configure or the build that failed, or empty
  std::vector<StorePackage> packages;
};

// Those of `names` that the failure points at: the error names the package, the output a file of
// its entry's or of an entry it was built against, or a header it installs that the compiler did
// not find.
std::set<std::string> pointed_at(const std::set<std::string>& names, const Error& error,
                                 const Failure& failure);

// The library file of `package` that the output wants as a shared one and mud's store has as a
// static one, or empty: `"libusb-1.0.a" is not a .so shared library`, or with Visual C++ a
// boost_x.lib that is not there where the entry has libboost_x.lib.
std::string wanted_shared(const StorePackage& package, std::string_view output);

// What to say after the error's own help: which of `dependencies`, those of mud.toml, is the
// likely cause, and `mud remove <name>`. `built_with` are those of the last build that worked,
// when one is known: only what was added since can have broken it. Empty when there is nothing to
// go back to. `along` are dependencies that an add brought along with another one: the way back is
// to remove that one, which removes both.
std::string way_back(const std::set<std::string>& dependencies,
                     const std::optional<std::set<std::string>>& built_with, const Error& error,
                     const Failure& failure,
                     const std::map<std::string, std::string>& along = {});

} // namespace mud
