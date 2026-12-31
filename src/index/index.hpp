// The library index, where it comes from, and the name map derived from it.
// Rules: docs/contracts/index.md.
#pragma once
#include <chrono>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud {

inline constexpr std::string_view library_file = "library.toml";
inline constexpr std::string_view source_file = "source.toml";
// The file at the root of an index that holds the number of its format, and the highest one that
// this mud reads (index.md, "How the format grows").
inline constexpr std::string_view format_file = "FORMAT";
inline constexpr int index_format = 1;

// What a reader is told of a library; it changes nothing about a build.
struct About {
  std::string title; // what people are shown in place of the name; empty: the name
  std::string description;
  std::string licence;
  std::vector<std::string> categories;
  std::string homepage;
  std::string documentation;
  std::map<std::string, std::string> install_first; // package manager -> what to install with it
};

// One version of one library: its library.toml with the version's source.toml laid over it
// (index.md, "How a version is put together").
struct IndexEntry {
  std::string name;
  std::string version; // satisfies is_library_version
  Pin source;          // complete: a git entry carries its commit, a url entry its hash
  std::vector<std::string> repositories; // other URLs that mean this library
  // The systems it is built on ("linux", "macos", "windows"), sorted; empty: every one.
  std::vector<std::string> systems = {};
  Settings settings;   // those that apply on one system; `cpp` is never set
  // What the index changes in the source. Read from a lockfile it has no texts.
  SourceChanges changes = {};
  // Why nobody should start using it; empty for a version that is not withdrawn.
  std::string withdrawn = {};
  // Which number of the library's versions breaks code when it changes, 0 for none; empty: what
  // compatible_versions takes without it.
  std::optional<int> breaks_at = {};
  About about = {};
  // The entry in one piece: what a lockfile records of it (lockfile.md, "Index entries"). Set by
  // read_library and read_index_entry, not by parse_index_entry.
  std::string text = {};
};

struct Index {
  std::vector<IndexEntry> entries; // sorted by name, then from the oldest version to the newest
  bool fetched = false; // load_index: these are the copy fetched from the index source

  // The newest version of a library: neither withdrawn nor a pre-release, when it has such a
  // one, else the highest. Null when there is no library of that name.
  const IndexEntry* find(std::string_view name) const;
  // That version of it, withdrawn or not; null when absent.
  const IndexEntry* find(std::string_view name, std::string_view version) const;
  // The newest version of it that somebody may start with, neither withdrawn nor a pre-release;
  // with `beside`, of those that fit together with that version. Null when there is none.
  const IndexEntry* newest(std::string_view name, std::string_view beside = {}) const;
  // Every version of it, oldest first; empty when absent.
  std::vector<const IndexEntry*> versions(std::string_view name) const;
  // Each library once, at find(name), by name.
  std::vector<const IndexEntry*> libraries() const;
};

// One file of the index: its name as errors give it, and its bytes.
struct IndexFile {
  std::string name;
  std::string text;

  bool operator==(const IndexFile&) const = default;
};

// The files of one library's folder.
struct LibraryFiles {
  struct Version {
    IndexFile source;
    SourceChanges changes = {};
  };
  IndexFile library;
  std::vector<Version> versions;
};

// What a key that this mud does not know is: an error in an index somebody writes, and nothing in
// one that was fetched, which may be written for a newer mud (index.md, "How the format grows").
enum class UnknownKeys { refused, ignored };

// Every version of one library, put together and checked, in the order of `files`. As for
// parse_index_entry, every system's settings are checked and those of `system` kept.
Result<std::vector<IndexEntry>> read_library(const LibraryFiles& files,
                                             std::string_view system = target_system(),
                                             UnknownKeys unknown = UnknownKeys::refused);

// The number in an index's FORMAT, given what the file holds.
Result<int> parse_index_format(std::string_view text);

// The index in the files of a folder that holds `libraries/`, each by its path in that folder
// with `/`; paths that are no file of an index are passed over (index_reads). `where` is put
// before a path in errors. Fails for a format that this mud does not read.
Result<Index> read_index(const std::vector<IndexFile>& files, std::string_view where = {},
                         std::string_view system = target_system(),
                         UnknownKeys unknown = UnknownKeys::refused);

// The same for a copy fetched from the index source, whose unknown keys are ignored. When that names a host, a stranger may have
// written it: a source it gives that names a folder or a file of this machine is an error.
Result<Index> read_fetched_index(const std::vector<IndexFile>& files, std::string_view where = {});

// Whether `url` names a host: a `<scheme>://` URL other than `file://`, or git's
// `user@host:path`. Not a local path, and not a `<transport>::<address>` remote helper.
bool names_host(std::string_view url);

// Whether mud reads the file at `path` of an index: a library.toml, a source.toml, a patch or
// file of a version, measured/installs.txt, measured/results.json or FORMAT.
bool index_reads(std::string_view path);
// Whether `path` is one of these files, a folder on the way to one, or what stands in its place.
bool index_leads_through(std::string_view path);
// The files of index_reads as patterns of git's sparse checkout.
std::vector<std::string> index_read_patterns();

// The files of the index in the folder `dir` that mud reads, by path. An error when it is no
// folder, which `what` names, when one cannot be read, when one or a folder on the way to it is a
// symbolic link, or when they are too large together.
Result<std::vector<IndexFile>> read_index_dir(const std::filesystem::path& dir,
                                              const std::string& what);

// The package a name that is not in the index most likely means, for the help of an error:
// the entry that has it as its name or among its `find` names (case ignored), else the entry whose name is
// closest to it, within two edits. Nullopt when neither exists.
struct PackageGuess {
  std::string name;
  bool by_find = false; // what was asked for is the entry's name in other case, or a `find` name
};
std::optional<PackageGuess> guess_package(const Index& index, std::string_view name);

// Parses an entry in one piece, as a lockfile records it: library.toml and source.toml in one.
// `file_name` is used in error messages. Every system's settings are checked; the entry holds
// those that apply on `system` ("linux", "macos" or "windows"; index.md, "Settings by system").
Result<IndexEntry> parse_index_entry(std::string_view toml_text, std::string_view file_name,
                                     std::string_view system = target_system());

// parse_index_entry, keeping the text in `text` with each `\r\n` turned into `\n`.
Result<IndexEntry> read_index_entry(std::string_view toml_text, std::string_view file_name);
// A library's own file, `mud-package.toml` at the root of its source (index.md, "The
// library's own file"): the settings of an index entry, without a source.
struct PackageFile {
  std::string name;    // optional and informative: empty when not given
  std::string version; // the same
  Settings settings;   // never sets `cpp`, `subdir` or `submodules`
};

// Parses a library's own file with the rules of an index file, less the source keys and the
// keys needed before the file can be read (`subdir`, `submodules`, `repositories`), which are
// errors that name the key. `file_name` is used in error messages. As for an index file, every
// system's table is checked and the result holds the settings that apply on `system`.
Result<PackageFile> parse_package_file(std::string_view toml_text, std::string_view file_name,
                                       std::string_view system = target_system());

// Sorts the entries and checks the rules that span files: no two with the same name and version,
// and no two libraries with the same CMake package name (compared without regard to case), or
// with the same normalised URL unless their tags or branches tell them apart (index.md, "Shared
// repositories").
Result<Index> make_index(std::vector<IndexEntry> entries);

// The index with the entries a lockfile recorded in place of the index's own of those names
// (lockfile.md, "Index entries"). An index entry that claims a CMake package name or a URL
// that a recorded entry claims is left out. Fails as make_index does.
Result<Index> with_locked_entries(const Index& index, std::vector<IndexEntry> locked);

// The index this process uses: that in the folder MUD_REGISTRY names when that variable is set;
// otherwise the copy fetched from the index source, when there is one and it loads; otherwise
// the files embedded under "index/". An entry that does not parse is an
// error; nothing is skipped. Never uses the network.
Result<Index> load_index();

// What one version installs that a project may ask for by name (index.md, "What versions
// install"): one row of the index's measured/installs.txt.
struct Installs {
  std::string package;
  std::string version;
  std::vector<std::string> modules;  // its pkg-config modules, without `.pc`
  std::vector<std::string> includes; // the names directly under its include folder
};

inline constexpr std::string_view installs_file = "measured/installs.txt";

// The rows of an `installs.txt`. A line that is empty or starts with `#` is skipped, and so is
// one with fewer than two words or a word other than `pc=` and `include=` after them.
std::vector<Installs> parse_installs(std::string_view text);

// The table of the index load_index uses: in MUD_REGISTRY's folder, else in the
// fetched copy, else the built-in one. Empty when there is none.
std::vector<Installs> load_installs();

// (package, version) -> the packages that version was built against on any system, and the programs
// of its build, as the index's builds measured them (index.md, "What versions need").
using MeasuredNeeds = std::map<std::pair<std::string, std::string>, std::set<std::string>>;

inline constexpr std::string_view results_file = "measured/results.json";

// Of a `results.json`. What is not as expected in it is passed over; a version no system built has
// no entry.
MeasuredNeeds parse_measured_needs(std::string_view json_text);

// That of the index load_index uses, found as load_installs finds its table.
MeasuredNeeds load_measured_needs();

// The packages, each once, whose rows hold `name` among `modules` (pkg-config) or `includes` (a
// header's first path component, as `openssl` of `openssl/ssl.h`), in row order. Case is ignored.
std::vector<std::string> packages_installing_module(const std::vector<Installs>& rows,
                                                    std::string_view module);
std::vector<std::string> packages_installing_header(const std::vector<Installs>& rows,
                                                    std::string_view header);

// What a project's input hash takes to notice a changed index entry (generated-cmake.md,
// "Regeneration"): the commit of the fetched copy, else the SHA-256 of the files load_index uses,
// by name and bytes, read but not parsed. Fails as load_index does on a MUD_REGISTRY that is not
// a readable folder.
Result<std::string> load_index_digest();

// ---------------------------------------------------------------------------- fetched index

// Where the index is fetched from (index.md, "Where it comes from").
struct IndexSource {
  std::string url;    // a git repository
  std::string branch; // empty: the remote's default branch
  std::string dir;    // the folder that holds the files, '/'-separated; empty: the root
  bool operator==(const IndexSource&) const = default;
};

// Reads `<url>[#[<branch>][:<folder>]]`; a relative path becomes absolute, from the current
// folder. Errors name MUD_INDEX.
Result<IndexSource> parse_index_source(std::string_view text);

// The source MUD_INDEX names, else names::default_index; nullopt when MUD_INDEX is `builtin`
// or MUD_REGISTRY is set, so that nothing is fetched.
Result<std::optional<IndexSource>> index_source();

// What the index in use is called where its word is noted for later builds: what MUD_INDEX names,
// or the default source, of which the index inside mud is a copy. Empty with MUD_REGISTRY, whose
// folder is for trying entries out, so nothing it says outlives the build.
std::string trusted_index();

// The folder of the copy fetched from `source` that is in use; nullopt when none was fetched.
std::optional<std::filesystem::path> fetched_index_dir(const IndexSource& source);

// Where `index`, which load_index gave, is from, for what `mud doctor` and `mud info` say.
struct IndexOrigin {
  enum class Kind { registry, fetched, builtin };
  Kind kind = Kind::builtin;
  std::string where;  // registry: the folder; fetched: the source, as status lines show it
  std::string commit; // fetched only
  std::optional<std::filesystem::file_time_type> fetched_at; // fetched only: when it was put in place
  bool passed_over = false; // builtin only: there is a fetched copy, which does not load
};
IndexOrigin index_origin(const Index& index);

// When a refresh is asked for: when the copy is older than the interval, or regardless.
enum class IndexRefresh { if_stale, always };
inline constexpr std::chrono::hours index_refresh_interval{24};

// Whether a refresh asked for `when` fetches, given when the last one was tried (nullopt:
// never) and the time now.
bool refresh_due(IndexRefresh when,
                 std::optional<std::filesystem::file_time_type> last_attempt,
                 std::filesystem::file_time_type now);

struct FetchedIndex {
  std::string commit;
  std::size_t entries = 0;
};

// Whether the newest index is known to need a newer mud than this one: a refresh found so, and
// none since has found another.
bool newer_index_waits();

// Fetches the index from its source into <home>/index/ now, and makes it the copy load_index
// uses once it has loaded. Fails when there is no source to fetch from (MUD_REGISTRY or
// `builtin`), when git is missing, when the fetch fails, or when the fetched files do not load
// with this mud or need a newer one; the copy in use is then unchanged.
Result<FetchedIndex> update_index();

// update_index when refresh_due says so and there is a source. A failure is a warning: the
// copy in use, or the built-in index, still answers. That the index needs a newer mud is said
// once. True when a new copy is in place.
bool refresh_index(IndexRefresh when);

// The key under which a repository or archive URL is compared (index.md, "URL
// normalisation"). Never fails: text that is not a URL comes back lower-cased.
std::string normalize_url(std::string_view url);

// What a tag or branch starts with, by which entries that share a repository are told apart
// (index.md, "Shared repositories"): the text before its first digit, all of it when it has
// none. Empty for an empty ref and for a commit (7 to 40 hexadecimal digits).
std::string ref_prefix(std::string_view ref);

// What the name map needs to know about one dependency of the root manifest.
struct NameSource {
  std::string name;
  std::vector<std::string> find; // the entry's effective `find` list
  std::vector<std::string> urls; // its source URL, when it has one of its own
  std::string version = {};      // the one the build has, when it is known
};

// One package a normalised URL means.
struct UrlClaim {
  std::string package;
  std::string ref_prefix; // ref_prefix of its tag or branch; empty when pinned by commit only
  bool operator==(const UrlClaim&) const = default;
};

// CMake package names and repository URLs -> package names.
struct NameMap {
  std::map<std::string, std::string> by_find; // lower-cased CMake package name -> package
  // Normalised URL -> the packages it means: one, or index entries that share a repository.
  std::map<std::string, std::vector<UrlClaim>> by_url;
  // Index packages built on other systems only (their `systems` leave this one out): package ->
  // the systems they are built on. Their names still mean them, for the errors that say so.
  std::map<std::string, std::vector<std::string>> elsewhere;
  // The versions the index has of each package, but for withdrawn ones, oldest first.
  std::map<std::string, std::vector<std::string>> versions;
  std::map<std::string, std::string> in_use; // package -> NameSource::version, where given

  // The package a `find_package(<cmake_name>)` means. Case is ignored. When that name means none,
  // the first of `names`, the lookup's own NAMES, that means one: find_package(QT NAMES Qt6 Qt5).
  std::optional<std::string>
  package_for_find(std::string_view cmake_name, const std::vector<std::string>& names = {}) const;
  // The package a declared repository or archive URL means. `url` is normalised here. Where
  // packages share the URL, the one whose ref_prefix is that of `ref` (a FetchContent GIT_TAG);
  // when `ref` has none, the one `name` (a FetchContent name) means by package_for_find. Empty
  // when nothing tells them apart (index.md, "Shared repositories").
  std::optional<std::string> package_for_url(std::string_view url, std::string_view ref = {},
                                             std::string_view name = {}) const;
};

// The index's names, then the root manifest's on top: where both claim a name or a URL, the
// manifest's dependency gets it. Two manifest dependencies that claim the same CMake package
// name, or a manifest dependency whose URL belongs to an index package of another name, is an
// error with exit_usage.
Result<NameMap> make_name_map(const Index& index, const std::vector<NameSource>& roots);

} // namespace mud
