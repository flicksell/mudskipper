// Looking at what a dependency build produced and what it touched: target discovery, the
// default-target rule, the leak checks and the shared-library check.
// Rules: docs/contracts/interception.md, "Target discovery", "Default targets", "Leak checks".
#pragma once
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "intercept/intercept.hpp"
#include "store/store.hpp"
#include "toolchain/toolchain.hpp"
#include "util/result.hpp"

namespace mud {

// ---------------------------------------------------------------------------- targets

// Everything one probe needs. The probe is a generated CMake project, configured with the
// hook like any other, that looks the entry's packages up and reports what they define.
struct ProbeRequest {
  Tools tools;
  std::filesystem::path toolchain_file;
  std::string build_type;
  std::map<std::string, std::string> environment; // the whole environment of the configure
  std::filesystem::path hook_file;
  std::filesystem::path work_dir; // emptied, then used for the probe project and its build
  // A folder the same CMake configured with the same toolchain file and environment, or empty. What
  // CMake found out about the compilers there, by compiling with them, it need not find out again
  // for each probe: only a probe takes it, whose build is thrown away.
  std::filesystem::path checked_build = {};

  // The entry being looked at. `names` holds the package's own name and its `find` names,
  // with `module_only` set where the settings say so; `config_dir` is ignored, because
  // finding the config files is the probe's job.
  KnownPackage entry;
  // What the entry was built against, and the allowlists.
  HookState visible;
  // The `components` setting: what a package that loads nothing without components is looked up
  // with, instead of the components its installed files name.
  std::vector<std::string> components = {};
};

// One thing an imported target gives to what links it, following its link interface through
// every target it names: a library file, a `-l` flag, a bare library name or a linker flag.
struct LinkItem {
  std::string target;
  std::string item;

  bool operator==(const LinkItem&) const = default;
};

// A file the inspection left out, relative to the prefix, and why.
struct SkippedFile {
  std::string path;
  std::string reason;

  bool operator==(const SkippedFile&) const = default;
};

// Include folders a package's config gives in `<Pkg>_INCLUDE_DIRS` or `<Pkg>_INCLUDE_DIR` rather
// than on its library target, which has none: folders relative to the prefix, in order.
struct TargetIncludes {
  std::string target;
  std::vector<std::string> dirs;

  bool operator==(const TargetIncludes&) const = default;
};

struct Discovery {
  std::vector<ExportedPackage> packages; // sorted by `find`, config packages first
  // What the imported targets of the probe link, for check_links: their library files and the
  // items of their link interfaces, followed through the targets they name.
  std::vector<LinkItem> links = {};
  // What the packages' files set, once loaded, in the variables their users read (FOO_LIBRARIES,
  // FOO_INCLUDE_DIRS), one item each, for check_variables: `target` is the variable.
  std::vector<LinkItem> variables = {};
  // Config files that stop with an error or reach outside the store, whole packages, with no
  // targets. And targets that cannot be used: an include folder or library file that does not
  // exist, or a linked `A::B` that neither their package nor what it loads defines; one entry
  // per target, holding it and its aliases. A package whose every target is unusable is not in
  // `packages`.
  std::vector<BrokenConfig> broken;
  // Config files that load and say they are not found, with why (`<Name>_NOT_FOUND_MESSAGE`):
  // one of their own dependencies is missing. No targets.
  std::vector<BrokenConfig> not_found = {};
  // Config files whose package name is not a valid one.
  std::vector<SkippedFile> skipped = {};
  // Library targets of `packages` that have no include folder, with those their config gives in
  // variables.
  std::vector<TargetIncludes> target_includes = {};
  // A package looked up Python's development files: a FindPython `Development` component, or
  // PythonLibs. mud builds no Python and takes none from the machine.
  bool python_development = false;
};

// Writes `lib/cmake/mud-generated/mud-includes.cmake` into the entry at `prefix`, which adds
// `includes` to their targets once a package of the entry is loaded, if those targets have none;
// removes it when `includes` is empty.
Result<void> write_target_includes(const std::filesystem::path& prefix,
                                   const std::vector<TargetIncludes>& includes);

// Runs the probe. An entry that exports no package at all is a Discovery with no packages,
// not an error. Fails when CMake cannot be started or the probe's own files cannot be written.
Result<Discovery> discover_targets(const ProbeRequest& request);

enum class DefaultRule {
  only_library, // the entry exports exactly one library target
  named,        // a target is named after the package
  spelled,      // one target is, but for `lib`, `static`, separators and its namespace
  none,         // the rule cannot choose
};

struct DefaultTargets {
  std::vector<std::string> targets; // one target, or empty when `rule` is none
  DefaultRule rule = DefaultRule::none;
};

// The default-target rule (rules 2 to 5). Pure. `name` is the mud package name, `find` its `find`
// names in the order the settings list them.
DefaultTargets default_targets(std::string_view name, const std::vector<std::string>& find,
                               const std::vector<ExportedPackage>& packages);

// All the rules of "Default targets": returns `configured` when non-empty (an error listing the
// exported targets if any named target does not exist), otherwise falls back to `default_targets`.
// Pure.
Result<std::vector<std::string>> select_targets(std::string_view name,
                                                const std::vector<std::string>& find,
                                                const std::vector<ExportedPackage>& packages,
                                                const std::vector<std::string>& configured);

// ---------------------------------------------------------------------------- generated packages

// A module a `.pc` file or a command line names, with the versions of it that do.
struct PkgConfigModule {
  std::string name;
  std::string op;      // <, <=, =, !=, >= or >; empty when any version does
  std::string version; // what `op` compares with

  bool operator==(const PkgConfigModule&) const = default;
};

// One `.pc` file as pkg-config reads it, its variables expanded.
struct PkgConfigFile {
  std::map<std::string, std::string> variables;
  std::string name;    // `Name:`
  std::string version; // `Version:`
  // The fields below are split into arguments as a shell would split them, quotes removed.
  std::vector<std::string> cflags;
  std::vector<std::string> libs;
  std::vector<std::string> libs_private;
  // `Requires`, `Requires.private` and `Conflicts`, each in order.
  std::vector<PkgConfigModule> requires_public;
  std::vector<PkgConfigModule> requires_private;
  std::vector<PkgConfigModule> conflicts;
};

// Parses the text of a `.pc` file. `predefined` holds the variables set before the file is read
// (pkg-config's `pcfiledir`); `overrides` those whose assignments in the file are ignored
// (pkg-config's `--define-variable`). Fails on a variable that is never defined or an unclosed
// quote.
Result<PkgConfigFile> parse_pkgconfig(std::string_view text,
                                      const std::map<std::string, std::string>& predefined = {},
                                      const std::map<std::string, std::string>& overrides = {});

// Gives each `-l<name>` of `pc` the name the library was installed under, where the folders of its
// `-L` hold no library of that name and exactly one `.lib` file that is `<name>` with the endings
// CMake projects give a static or debug library with Visual C++: zlib.pc says `-lz` for
// `libzsd.lib`, tidy.pc `-ltidy` for `tidy_staticd.lib`.
void use_installed_names(PkgConfigFile& pc);

// What the `pkg-config` program mud provides prints and returns.
struct PkgConfigOutput {
  int exit_code = 0;
  std::string out;
  std::string err;
};

// Whether the flags for the folders the compiler and the linker search by themselves
// (`-I/usr/include`, `-L/usr/lib`) are printed: pkg-config leaves them out unless told otherwise,
// as they would put the machine's folders before others and break `#include_next`.
struct PkgConfigSystemFlags {
  bool cflags = false; // PKG_CONFIG_ALLOW_SYSTEM_CFLAGS, --keep-system-cflags
  bool libs = false;   // PKG_CONFIG_ALLOW_SYSTEM_LIBS, --keep-system-libs
};

// The `pkg-config` program mud provides (interception.md, "What the hook cannot see"). `args` are pkg-config's command-line arguments;
// `.pc` files are looked for in `dirs`, in order, and nowhere else. Covers what CMake's
// FindPkgConfig and hand-written calls use: --modversion, --exists, --cflags[-only-I|-only-other],
// --libs[-only-L|-only-l|-only-other], --static, --variable, --define-variable, version
// constraints, the --*-version checks, --print-requires[-private], --print-variables,
// --list-all, --version and the error options.
PkgConfigOutput pkg_config_program(const std::vector<std::string>& args,
                                   const std::vector<std::filesystem::path>& dirs,
                                   PkgConfigSystemFlags system = {});

struct Roots;

// A package an entry was built against, as generating a package for the entry sees it.
struct BuiltAgainst {
  std::string name; // the mud package name
  std::filesystem::path prefix;
  EntryMeta meta;
};

// Whether the entry at `prefix` holds anything of a library: a header under `include/`, a
// library or a `.pc` file. One that holds a CMake package and none of these is a package of CMake
// modules (extra-cmake-modules), not a library whose install went wrong.
bool installs_library(const std::filesystem::path& prefix);

// Writes a CMake package into the entry at `prefix`, under `lib/cmake/mud-generated/`, for an
// entry whose own packages (`found`) define no target. Its targets are `<name>::<pc name>`, one
// per `.pc` file, when the entry has any; else `<name>::<name>`, an INTERFACE target for headers
// alone or an imported library for headers and exactly one static library, which links the
// default targets of everything in `built_against`. Its name is `name`, or `<name>-mud` when one
// of `found` already has that name. Returns what it wrote, for the metadata; fails, saying what
// the entry holds, when no rule applies, and fails on a path a `.pc` file names that lies outside
// the prefix, the prefixes of `built_against` and the platform's part of `roots.platform`.
// A `.pc` file whose name is not a valid name, and a flag or module it cannot carry over
// safely, is left out and added to `skipped`.
Result<GeneratedPackage> generate_package(std::string_view name,
                                          const std::filesystem::path& prefix,
                                          const std::vector<ExportedPackage>& found,
                                          const std::vector<BuiltAgainst>& built_against,
                                          const Roots& roots,
                                          std::vector<SkippedFile>& skipped);

// ---------------------------------------------------------------------------- leaks

// What is the platform's under platform roots that hold more than the platform: on Linux,
// /usr also holds every installed development package. A name that ends in '*' stands for every
// name that begins with what comes before it.
struct PlatformContents {
  // Library names as `-l` takes them: "c", "stdc++", "X11".
  std::vector<std::string> libraries;
  // The first component of a header's path below a platform root's `include` folder, after a
  // multiarch folder (`x86_64-linux-gnu`) if there is one: "stdio.h", "sys", "X11".
  std::vector<std::string> headers;
  // Further folders whose headers are the platform's: those the system .pc files name in -I.
  std::vector<std::filesystem::path> include_dirs;
  // The .pc names pkg-config finds on the machine: those of the system .pc folder.
  std::vector<std::string> pc_names;
};

// The C and C++ runtime and toolchain of Linux, and the packages of the system allowlist as the
// system .pc folder `system_pc_dir` holds them: the libraries its files link (`-l` in Libs and
// Libs.private), the folders they name in -I, and the headers of the allowlist's table.
PlatformContents linux_platform_contents(const std::filesystem::path& system_pc_dir);

// The folders a dependency build may take files from.
struct Roots {
  // mud's own folders and files (the store, the sources, this build, the toolchain file, the
  // hook) and the compiler's own folders. Anything under one of these is never reported.
  std::vector<std::filesystem::path> allowed;
  // The platform: the SDK on macOS; /usr, /lib, /lib32 and /lib64 on Linux. Libraries and
  // headers under one of these are noted, not refused, unless `platform_contents` says they are
  // not the platform's.
  std::vector<std::filesystem::path> platform;
  // Set on Linux: the only libraries and headers under `platform` that are the platform's. A
  // library file reached through a symbolic link must be the platform's by both names. Unset,
  // everything under `platform` is (the macOS SDK).
  std::optional<PlatformContents> platform_contents = std::nullopt;
  // The folders of the tools mud pinned, from `interpreter_dirs`: what lies under one is that
  // tool's, recorded as tool use by the cache check and accepted by the header check. A folder
  // that holds a platform root, an ignored prefix or the root folder is not one.
  std::vector<std::filesystem::path> tools = {};
  // Set on Windows: the folders the linker searches (LIB), where a system library's file is.
  std::vector<std::filesystem::path> linker_dirs = {};
  // The folders of an SDK outside the platform that the build was let look in (Vulkan's, which
  // VULKAN_SDK names): what lies under one is the platform's, all of it on every system. A folder
  // that holds more, as for `tools`, is not one.
  std::vector<std::filesystem::path> sdks = {};
};

// The folders of the Python interpreter `python` (its installation and its include folders), as
// it reports them, links resolved; empty when `python` is empty or does not answer.
std::vector<std::filesystem::path> interpreter_dirs(const std::filesystem::path& python);

// Whether a dependency may use `path`: it lies under `roots.allowed` or `roots.sdks`, or under
// `roots.platform` and is the platform's, by the rules of the leak checks. Links are resolved.
bool allowed_path(const std::filesystem::path& path, const Roots& roots);

// The files that the builds written in `build_ninja`, the text of the build.ninja CMake generated
// in `build_dir`, start from: what a configure read (CMake lists it to know when to run again),
// sources, and what custom commands depend on. Absolute, in order, each once, without those under
// `build_dir`, which the build makes. Headers are not among them: a compiler finds those.
std::vector<std::filesystem::path> build_inputs(std::string_view build_ninja,
                                                const std::filesystem::path& build_dir);

struct Leak {
  std::string where;          // the cache entry, the object file or the installed file
  std::filesystem::path path; // what was picked up from the machine
};

struct CacheFindings {
  std::vector<Leak> leaks;
  std::vector<PathNote> tools_used;
  std::vector<PathNote> system_paths;
  std::vector<PathNote> programs_link = {}; // the header check's, added by the engine
};

// The cache check, on the text of a CMakeCache.txt. Looks paths up on disk to see whether
// they exist and what they are, and reads nothing else.
CacheFindings check_cache(std::string_view cache_text, const Roots& roots);

struct HeaderFindings {
  std::vector<Leak> leaks;
  std::vector<PathNote> programs_link; // `entry` is the program, `path` the library's file
};

// The header check, on what `ninja -t deps` printed for `build_dir`. Relative paths are resolved
// against `build_dir` before classifying. One Leak per header outside `roots.allowed` and
// `roots.platform`; `where` is the first object file that read it. A library file read for
// anything but an object is an input of a linker, so what was made is a program (or a shared
// library, which no entry may install) and nothing a consumer links: it is noted, not refused.
HeaderFindings check_headers(std::string_view ninja_deps_text,
                             const std::filesystem::path& build_dir, const Roots& roots);

// A flag of a `.pc` file that holds a `;`: a CMake list the library wrote where pkg-config wants
// words (assimp's `-loptimized;<zlib>;debug;<zlib>`).
struct ListFlag {
  std::string file; // the `.pc` file, relative to the prefix
  std::string flag;
};

// A `-l` flag of a `.pc` file for a library the package holds, but in none of the folders the
// file names (mimalloc's names `lib`, and its static library is in `lib/mimalloc-3.4`).
struct MisplacedLibrary {
  std::string file; // the `.pc` file, relative to the prefix
  std::string flag;
  std::string library; // where it is, relative to its prefix
};

struct InstalledFindings {
  std::vector<Leak> leaks;
  std::vector<UnresolvedRequire> unresolved;
  std::vector<ListFlag> list_flags;
  std::vector<MisplacedLibrary> misplaced;
};

// The installed-files check: paths outside the roots named in the `.cmake`, `.pc` and `.cps`
// files under `prefix`, and under the platform roots those that are not the platform's. With
// `roots.platform_contents` set, a `.pc` file's `-l` flags must also name a library of `prefix`
// or of `built_against` (install prefixes) or of the platform; one in another folder of those
// prefixes than the file says is `misplaced`. A module a `.pc` file requires
// that is a `.pc` file of none of those, nor of the platform's, is not a leak but `unresolved`:
// the machine is not looked at for it. A file that is a copy of a file of the same name under
// `sources` (the package's source folder) is not reported as leaking: it holds what the
// package's authors wrote, not what the build found on this machine.
Result<InstalledFindings> check_installed_files(
    const std::filesystem::path& prefix, const Roots& roots,
    const std::vector<std::filesystem::path>& built_against = {},
    const std::filesystem::path& sources = {});

// The link check: the items in `links` that bring a library from the machine that is not the
// platform's. A `-l` flag or a bare name is resolved by the linker on the machine, so it must
// name a platform library, or one that the folders `library_prefixes` (install prefixes) hold.
// Nothing is refused while `roots.platform_contents` is unset. `where` is the target.
std::vector<Leak> check_links(const std::vector<LinkItem>& links, const Roots& roots,
                              const std::vector<std::filesystem::path>& library_prefixes);

// The same for what a package gives in variables: the libraries as check_links judges them, and
// the folders that the machine has and that are neither mud's nor the platform's. `where` is the
// variable.
std::vector<Leak> check_variables(const std::vector<LinkItem>& variables, const Roots& roots,
                                  const std::vector<std::filesystem::path>& library_prefixes);

// Shared libraries under `prefix`, as paths relative to it, sorted: files named `*.dylib`,
// `*.so`, `*.so.*` or `*.dll`, and folders named `*.framework`. Symbolic links are not listed.
Result<std::vector<std::string>> find_shared_libraries(const std::filesystem::path& prefix);

// Whether a DLL under `prefix` can be linked: a `.lib` file is installed with it.
bool installs_import_library(const std::filesystem::path& prefix);

// The names an ELF file asks the loader for (DT_NEEDED), in its order; none for any other file.
std::vector<std::string> needed_libraries(std::string_view elf);

// What the shared libraries `files`, relative to `prefix`, load that is neither in the lib folders
// of `library_prefixes` (install prefixes), nor beside one of them, nor the platform's. It is in the
// file alone, where no package says it. Nothing is refused while `roots.platform_contents` is
// unset. `where` is the library, `path` the name it asks for.
Result<std::vector<Leak>> check_shared_libraries(
    const std::filesystem::path& prefix, const std::vector<std::string>& files, const Roots& roots,
    const std::vector<std::filesystem::path>& library_prefixes);

// Folders under `prefix` that hold at least one `.pc` file, relative to it, sorted.
Result<std::vector<std::string>> find_pkgconfig_dirs(const std::filesystem::path& prefix);

} // namespace mud
