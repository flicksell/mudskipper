// Where the libraries of a configured build really come from: mud's store or this machine, decided
// by the path of what was found or linked, not by how it was looked up. Rules:
// docs/contracts/wrapped.md, "Where a package comes from".
#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "driver/driver.hpp"
#include "index/index.hpp"
#include "store/store.hpp"

namespace mud {

// The index, its name map and the table of what its entries install, for naming packages.
struct PackageNamer {
  std::optional<Index> index;
  std::optional<NameMap> map;
  std::vector<Installs> installs;

  PackageNamer();

  // The package a pkg-config module, header, file or library name means: by the table of what
  // entries install (a module, or a header's first folder or file), else by candidates() of the
  // name and, for a header in a folder, of that folder (`openssl/ssl.h` gives openssl).
  std::optional<std::string> package_for(std::string_view name, MissingLookup::Kind kind) const;
};

// The names an index package could be known by for a file or module name: `pcre2.h` gives
// pcre2; `libsixel` libsixel and sixel; `gtk+-3.0` gtk+-3.0, gtk+ and gtk.
std::vector<std::string> candidates(std::string_view name);

// `foo` of FOO_LIBRARY, FOO_INCLUDE_DIR and the like, the result variables Find modules use; the
// whole name in lower case otherwise.
std::string variable_base(std::string_view variable);

// The name a linker takes for a library file: libz.so.1, libz.a, libz.1.dylib and z.lib give `z`.
// Nothing for a file that is no library.
std::optional<std::string> library_stem(const std::filesystem::path& file);

// What one statement of a `build.ninja` passes to the compiler or the linker, as written there.
struct BuildStatement {
  std::string_view output;
  std::string_view defines;
  std::string_view includes;
  std::string_view link_flags;
  std::string_view link_path;
  std::string_view link_libraries;
};
void each_statement(std::string_view ninja, const std::function<void(const BuildStatement&)>& use);
// The words of one of those values, without Ninja's and the shell's quoting.
std::vector<std::string> build_words(std::string_view value);
// The folders among the words of `includes`.
std::vector<std::string> include_folders(std::string_view includes);
// The library files among the words of a link: each absolute path as it is, and each `-l<name>`
// as the file of that name in the first `-L` folder that has one, else as it is.
std::vector<std::string> linked_libraries(std::string_view link_flags, std::string_view link_path,
                                          std::string_view link_libraries);
// The libraries a `build.ninja` links by name alone (`-lfoo`, `foo.lib`), which the linker looks
// for: what CMake makes of a plain name that is no target. In order, each once.
std::vector<std::string> linked_by_name(std::string_view ninja);

// A store entry a build was configured with.
struct StoreLibrary {
  std::filesystem::path prefix;
  EntryMeta meta;
  std::set<std::string> stems; // library_stem of each library it installs
};
// Those the last build into `build_dir` used, as `.mud/state.json` records them. Reads only.
std::vector<StoreLibrary> store_libraries(const std::filesystem::path& project_root,
                                          const std::filesystem::path& build_dir);

// One way a build reaches a package's files.
struct Way {
  enum class Kind { find_package, pkg_config, variable, link, include };
  Kind kind = Kind::find_package;
  std::string name;  // the CMake package, module or variable; for a link, the file
  std::string place; // Place::source of what was found; empty when that is not known
};
// "pkg-config module `libenet`".
std::string way_text(const Way& way);

// One package of a build, however many ways the project looks it up.
struct UsedPackage {
  std::string name;    // as the project first names it
  std::string package; // the store entry's or the index's name for it, or empty
  std::vector<Way> store;
  std::vector<Way> machine;
};
// Every package the project's own CMake found in the store or outside the project. Not the
// platform's. For the libraries of `store` also what the build compiles and links with.
std::vector<UsedPackage> used_packages(const std::filesystem::path& project_root,
                                       const Lookups& lookups,
                                       const std::vector<StoreLibrary>& store,
                                       const PackageNamer& namer);

// Where the machine's ways of a package are: "this machine: /usr", or with two places
// "this machine: /opt/x and pkg-config: /usr".
std::string machine_places(const UsedPackage& used);

// How a dependency, whose entry is in `store`, fared in the last build; nothing when that build
// did not have it.
struct Taken {
  bool store = false;        // the project takes the store's copy somewhere
  bool unlinked = false;     // ...but links none of the libraries the entry has
  bool headers = false;      // the build compiles with the store's headers
  std::vector<Way> machine;  // and where it takes this machine's
};
std::optional<Taken> taken(const std::string& dependency, const std::vector<StoreLibrary>& store,
                           const std::vector<UsedPackage>& used);
// What to tell the user when that is not the store's copy alone, else empty.
std::string taken_text(const std::string& dependency, const Taken& taken);

// A package of the index that has to move to mud together with another one.
struct MovesAlong {
  std::string package;
  std::string with; // the package whose move takes it along
  std::string why;  // "the project asks `Qt6` for `Svg`"
};
// What moves along with the packages `added`, by the lookups of the last configure (wrapped.md,
// "Packages that move together"): the parts of an added package that the project asks for and
// other packages of the index provide, and the packages of this machine whose CMake files are
// made for this machine's copy of it. None of `known`, the dependencies there are.
std::vector<MovesAlong> moves_along(const std::vector<Request>& requests, const NameMap& map,
                                    const std::set<std::string>& added,
                                    const std::set<std::string>& known);
// The same for `mud add <names>...` in the CMake project at `project_root`. Reads only.
std::vector<MovesAlong> packages_along(const std::filesystem::path& project_root,
                                       const std::vector<std::string>& names);

// What a `mud add` of `names` can say of the version the project asks for before anything is built:
// the project asks for another first number of its version (SFML 2, where the index has 3).
struct VersionAsked {
  // The library's package takes its own first number only, as this machine's copy shows: the add
  // stops.
  std::optional<Error> refused;
  // A Find module of the project's own decides, which nothing tells: a warning each.
  std::vector<std::string> doubts;
};

// Not for a name with a version ("fmt@11.2.0"): that one the user chose. From the last configure;
// empty when there is none.
VersionAsked version_asked(const std::filesystem::path& project_root,
                           const std::vector<std::string>& names);

// The help for a configure that stops because a package of this machine was made for this machine's
// copy of a library that is now the store's ("The INTERFACE_SDL2_SHARED property of
// "SDL2_mixer::SDL2_mixer" does not agree"), else empty.
std::string mixed_copies_help(std::string_view output, const PackageNamer& namer);

// What to say when a build fails after `moved` came to mud and what it says names a library of this
// machine that was made for this machine's copy of one of them: protobuf for abseil, whose names
// hold its version. Such a library has to move too. Empty when there is none.
std::string made_for_help(std::string_view output, const std::vector<Request>& requests,
                          const std::vector<StoreLibrary>& store,
                          const std::set<std::string>& moved,
                          const std::set<std::string>& dependencies, const PackageNamer& namer);

// What to say when CMake stops at a target that the project links and that the package of
// `dependencies` it belongs to does not have: libevent::openssl of a libevent built without OpenSSL.
// Empty when `output` says nothing of the kind.
std::string missing_target_help(std::string_view output, const PackageNamer& namer,
                                const std::set<std::string>& dependencies);

// "7 packages from this machine and 2 files its configure downloads, with no hash"; empty for
// nothing.
std::string machine_use_text(std::size_t packages, std::size_t downloads);

} // namespace mud
