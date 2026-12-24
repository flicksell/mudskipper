// Downloads a configure makes itself, with file(DOWNLOAD), which mud's offline configures stop
// (interception.md, "Downloads during a configure"). After a configure fails, it is run again
// with CMake's trace to see them; one that gives a hash CMake checks is fetched once into the
// per-user folder and given to the configure, and any other is named in the error.
#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "util/result.hpp"

namespace mud {

// One file(DOWNLOAD) of a configure, its arguments as the trace shows them, expanded.
struct Download {
  std::string url;
  std::filesystem::path destination; // as given: absolute, else empty (none, or relative)
  std::string hash;                  // EXPECTED_HASH as given, EXPECTED_MD5 as `MD5=<hex>`; or empty
  std::filesystem::path from;        // the file that asked
  std::size_t line = 0;
  // Set for a FetchContent_Populate (CPM.cmake before 0.40 fetches with it), which
  // FETCHCONTENT_FULLY_DISCONNECTED stops: the name it populates, as written. `url` is then what
  // its declaration names, `git` whether as GIT_REPOSITORY, `ref` its GIT_TAG, `hash` its
  // URL_HASH (URL_MD5 as `MD5=<hex>`), `subdir` its SOURCE_SUBDIR, and `from` and `line` the
  // call that led to it in the source's own files.
  std::string populate = {};
  bool git = false;
  std::string ref = {};
  std::string subdir = {};
  // A FetchContent_Populate that names its source in the call itself rather than in a
  // declaration: CMake gives no way to hand it a folder, so mud answers it only when CPM.cmake
  // made it (`cpm`), through CPM's own CPM_<name>_SOURCE.
  bool direct = false;
  bool cpm = false; // made on the way of a CPMAddPackage call
};

// "<file>:<line>" of where `download` was asked for, the file relative to `base` (both as their
// links resolve: CMake may name a folder by another path than mud does).
std::string download_place(const Download& download, const std::filesystem::path& base);

// The arguments that make a configure write CMake's trace, its variables expanded, to `trace`.
std::vector<std::string> trace_arguments(const std::filesystem::path& trace);

// The file(DOWNLOAD) and FetchContent_Populate calls of a trace written with trace_arguments(),
// in order. Those of a file:// URL are left out: they work offline. A FetchContent_Populate is
// placed at the innermost call on its way that is in a file under one of `source_roots` and outside
// `build_dir` (where a downloaded CPM.cmake is).
std::vector<Download> traced_downloads(std::string_view trace,
                                       const std::vector<std::filesystem::path>& source_roots = {},
                                       const std::filesystem::path& build_dir = {});

// Whether a CMake file under `root` (a CMakeLists.txt or a .cmake file, outside .git, .mud and
// CMake build folders) has the word DOWNLOAD, or calls FetchContent_Populate: only then can its
// configure have made a download.
bool mentions_download(const std::filesystem::path& root);

// Whether mud gives `download` to a configure whose build folder is `build_dir`: it gives a hash
// CMake checks, which makes CMake skip the download when the file is there with that hash, and
// its destination is inside the build folder, where mud writes.
bool can_provide(const Download& download, const std::filesystem::path& build_dir);

// The hash of `file` in `algorithm` (as CMake names it: MD5, SHA1, SHA256, ..., SHA3_512), in
// lower case. SHA256 is computed here; the others by CMake's file(<algorithm>), with `cmake`.
Result<std::string> file_hash(const std::filesystem::path& cmake,
                              const std::filesystem::path& file, std::string_view algorithm);

// Fetches `download` once into `<home>/downloads/<algorithm>-<hash>`, checked against its hash,
// and copies it to its destination. Prints `Downloading`. Only for one can_provide() accepts.
Result<void> provide_download(const Download& download, const std::filesystem::path& home,
                              const std::filesystem::path& cmake);

// The error of `name`'s failed configure that made the downloads `stopped` (one at least).
// Files are named relative to `base`. `dependency`: `name` is a dependency, whose settings are
// its entry in mud.toml, rather than the project.
Error stopped_download_error(std::string_view name, const std::vector<Download>& stopped,
                             const std::filesystem::path& base,
                             const std::filesystem::path& build_dir, bool dependency);

// Whether the failure of a configure whose output (stdout and stderr) is `output` follows from
// stopping `download`: a FetchContent_Populate stops the configure itself; a file(DOWNLOAD)
// when CMake's error messages (each its `CMake Error` line, its indented lines and its call
// stack) name its URL, its destination, the file and line that made it, or a download at all,
// or when the output has no CMake error to tell.
bool failure_follows(const Download& download, std::string_view output);

// What became of the downloads of a failed configure.
struct DownloadOutcome {
  bool retry = false;          // some were given to it: configure again
  std::optional<Error> error;  // none could be, and some were stopped: the error to give
  std::string stopped = {};    // with `error`: which, for a configure that went on without them
  // FetchContent_Populate calls of declared content, which the caller answers: it pins and
  // fetches each source and configures again with FETCHCONTENT_SOURCE_DIR_<NAME> naming it.
  std::vector<Download> populate = {};
};

// Whether a configure's output says that a FetchContent_Populate found no source: with
// FETCHCONTENT_FULLY_DISCONNECTED that is a warning only, unless policy CMP0170 is NEW, so the
// configure may succeed without the content.
bool populate_unsatisfied(std::string_view output);

// FETCHCONTENT_SOURCE_DIR_<NAME>: the variable that hands a declared FetchContent_Populate (and
// FetchContent_MakeAvailable) of `name` a folder, so that nothing is downloaded.
std::string source_dir_variable(std::string_view name);

// CPM_<name>_SOURCE: the variable that has CPM.cmake take a folder for its package `name` (its
// NAME, as written) instead of fetching it, also where it populates in the direct form
// (`DOWNLOAD_ONLY`, or with a source cache).
std::string cpm_source_variable(std::string_view name);

// After `name`'s configure in `build_dir` failed, printing `output`: when a CMake file under one
// of `source_roots` (its source, and those of the libraries built with it) mentions a download, runs `traced` (the same configure with the given extra
// arguments) and reads its trace. Each download it can give whose destination is none of those
// of `provided` is fetched, given and added to `provided`; then the outcome is to retry. A
// FetchContent_Populate of declared content whose name (lower case) is not in `populated` goes
// to the outcome's `populate`. Otherwise those stopped that the failure follows from
// (failure_follows) make the error. None of these, when the configure made no such download.
Result<DownloadOutcome>
handle_downloads(std::string_view name, const std::vector<std::filesystem::path>& source_roots,
                 const std::filesystem::path& build_dir, const std::filesystem::path& base,
                 bool dependency, std::string_view output, std::vector<Download>& provided,
                 const std::set<std::string>& populated,
                 const std::function<Result<int>(const std::vector<std::string>&)>& traced,
                 const std::filesystem::path& home, const std::filesystem::path& cmake);

} // namespace mud
