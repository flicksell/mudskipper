// File helpers shared across modules.
#pragma once
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#include "util/result.hpp"

namespace mud {

Result<std::string> read_file(const std::filesystem::path& path);
// `path`, of a file of the project, as messages name it: from the current folder when it is in it
// or below, else whole.
std::filesystem::path as_named(const std::filesystem::path& path);

namespace internal {
// What this process has done so far, for the tests of what a step costs: how many files it read
// whole, how many folder trees it went through for a project's CMake files, and how many times it
// read the whole index.
struct Work {
  std::size_t files_read = 0;
  std::size_t trees_walked = 0;
  std::size_t indexes_read = 0;
  bool operator==(const Work&) const = default;
};
Work work_done();
void count_tree_walk();
void count_index_read();
} // namespace internal

// Writes atomically (temporary file, then rename), creating parent folders. A symbolic link at
// `path` is replaced by the file, never written through.
Result<void> write_file(const std::filesystem::path& path, std::string_view content);

// Like write_file, but leaves the file untouched when it already holds `content`.
// Returns true when the file was written.
Result<bool> write_file_if_changed(const std::filesystem::path& path, std::string_view content);

// What `relative` must be below `root`: a folder, or a file.
enum class PathKind { folder, file };

// Fails, naming the path, when a part of `relative` below `root` is a symbolic link (on Windows
// also a junction), or is not a folder (the last part: not `kind`). Parts that do not exist are
// fine. Used before writing or deleting below a folder whose contents a project or an archive
// controls, so that nothing lands outside it through a link.
Result<void> check_no_links(const std::filesystem::path& root,
                            const std::filesystem::path& relative, PathKind kind);

// `path` from `folder` when it is in it, `.` when it is that folder, by what the two say: no link is
// followed. `/p/..data` is in `/p`, `/p/../q` is not, and `/p/` is `/p`. On Windows small and capital
// letters are the same. Nothing for a path that is not inside, nor for an empty one. A relative path
// that does not lead out is inside `.`.
std::optional<std::filesystem::path> path_inside(const std::filesystem::path& path,
                                                 const std::filesystem::path& folder);
bool is_inside(const std::filesystem::path& path, const std::filesystem::path& folder);

// Whether `path`, symbolic links followed, is `folder` or inside it (links in `folder` followed
// too). A path that cannot be resolved is not inside.
bool resolves_inside(const std::filesystem::path& path, const std::filesystem::path& folder);

// `path`, absolute, with each part in the case it has on disk and the drive's letter in upper case,
// on Windows; elsewhere, and for parts that do not exist, as it is. Links and short names stay.
std::filesystem::path case_on_disk(const std::filesystem::path& path);

// The per-user folder: $MUD_HOME, else ~/.mud, else %LOCALAPPDATA%\mud on Windows.
Result<std::filesystem::path> home_dir();

// Windows. Whether `path` is on a share of the network that has no drive letter, `\\server\share\...`,
// which cmd.exe cannot have as its current folder. CMake and Ninja start cmd.exe for every link.
bool on_share(const std::filesystem::path& path);

namespace internal {
// What is wrong with `value`, a MUD_HOME that was written for a shell and reached mud as it was
// written: quotes, a `~`, or on Windows `%NAME%`. Else empty. mud would make a folder of that name in
// each folder it is started in.
std::string unexpanded(std::string_view value, bool windows);
} // namespace internal

// Walks up from `start` to the nearest folder containing the manifest. The one in `start` is used
// whoever it belongs to. Above it the walk ends at a folder, or a manifest, of another user than
// the one who runs mud or owns `start`: /tmp/mud.toml is not the project of whoever builds in
// /tmp/x. On Windows what belongs to the administrators or the system is the user's too. A
// manifest passed over for that is put in `refused`.
// With `wanted`, the walk goes on past a folder whose manifest it answers false for.
using WantedFolder = std::function<bool(const std::filesystem::path& folder)>;
std::optional<std::filesystem::path> find_project_root(const std::filesystem::path& start,
                                                       std::filesystem::path* refused = nullptr,
                                                       const WantedFolder& wanted = {});
namespace internal {
// The walk for `user`, with the owner of a path as `owner` gives it (nothing: it is not there).
std::optional<std::filesystem::path> find_project_root(
    const std::filesystem::path& start, const std::string& user,
    const std::function<std::optional<std::string>(const std::filesystem::path&)>& owner,
    std::filesystem::path* refused, const WantedFolder& wanted = {});
} // namespace internal

// Regular files under `root`, recursively, as paths relative to `root` using '/',
// sorted by path. Hidden files and folders (leading '.') are skipped.
// A missing `root` gives an empty list.
// A link to a file counts as the file. A link to a folder is passed over, but for those in the
// folders directly under `root` that `linked` names, and those folders themselves: there it is a
// folder like any other, under the link's name, unless the folder it leads to holds `root` or is
// already listed in the same one of `linked` (so that no file is listed there twice, and links
// that lead round in a circle end).
std::vector<std::string> list_files(const std::filesystem::path& root,
                                    const std::set<std::string>& linked = {});

// Whether `folder` is on a disk mounted with `noexec`, where no file counts as a program. Asked on
// Linux only: elsewhere false.
bool lets_no_program_run(const std::filesystem::path& folder);

// `path` relative to `base` with '/' separators on every platform.
std::string generic_relative(const std::filesystem::path& path, const std::filesystem::path& base);

// The variable's value as UTF-8, or nullopt when it is not set.
std::optional<std::string> get_env(std::string_view name);

// std::filesystem::rename. On Windows it is tried again for about a second while another
// process, such as a virus scanner or the search indexer, holds the file open.
void rename_path(const std::filesystem::path& from, const std::filesystem::path& to,
                 std::error_code& error);

// Takes write permission from everyone on `root` and everything under it (on Windows: sets the
// read-only attribute). Symbolic links are left alone. Undone by whoever deletes the tree.
Result<void> make_read_only(const std::filesystem::path& root);

// Whether the owner may not write to `path`. False when it cannot be read.
bool is_read_only(const std::filesystem::path& path);

// Whether a missing write permission stops this process: false for root on POSIX, which may write
// anywhere.
bool read_only_binds();

// Copies the file `from`, or the file it is a link to, to `to`, which must not exist. Its blocks are
// shared where the file system can, so that the copy takes no space.
void copy_one_file(const std::filesystem::path& from, const std::filesystem::path& to,
                   std::error_code& error);

// Copies the folder `from` to `to`, which must not exist (its parent folders are created), with
// every copy writable by the owner whatever `from` allows. Symbolic links are copied as links.
// Files are cloned where the file system can share their blocks (clonefile on macOS, FICLONE on
// Linux), else copied. Files keep their modification times, which `make` compares.
Result<void> copy_tree(const std::filesystem::path& from, const std::filesystem::path& to);

// Removes `path` and everything under it, as std::filesystem::remove_all does, also when files
// or folders in it are read-only (a source of the store, or what a build copied from one):
// write permission is given back to everything under it but links, and the removal is tried
// again. A missing `path` is no error. Links are removed, never followed.
//
// On Windows a file that is open elsewhere cannot be removed: it is tried for a second, as for
// rename_path, and `kept`, when given, is then the first of those that are still there.
std::error_code remove_tree(const std::filesystem::path& path,
                            std::filesystem::path* kept = nullptr);

// The same, as an error that names what could not be removed, and says what to do about it.
Result<void> remove_folder(const std::filesystem::path& path);

// Windows: an error when another program holds the file `path` so that it can be neither written nor
// replaced, tried for a second as for rename_path. A file that is not there, or that may not be
// written for another reason, is no error here.
Result<void> check_not_held(const std::filesystem::path& path);

// Windows: what to do when something failed on `path`, or on what is made in that folder, when it
// is longer than `most` characters: the message of the system, "no such file or directory", does
// not say so. Else empty.
std::string long_path_help(const std::filesystem::path& path, std::size_t most);

// What to do about an error whose message `reason` says that a disk is full, or that a file of the
// per-user folder cannot be written; empty for another one.
std::string disk_help(std::string_view reason);

// Whether `output` says that a disk is full, as the C library, Windows or its linker put it.
bool disk_full(std::string_view output);

// What is under `root`, to compare it with later: one line for each file and link, sorted, its
// size (`-` for a link), a tab, and its path relative to `root`, with `/`.
Result<std::string> file_list(const std::filesystem::path& root);

// The first file of `list`, which file_list made of `root`, that is not there any more or has
// another size; empty when there is none. Files that were added are nothing.
std::string damaged_file(const std::filesystem::path& root, std::string_view list);

// What `error` says, written as mud's messages are: on Windows the system's text, which starts
// with a capital and ends with a full stop, is given a lower-case start and no full stop.
std::string os_message(const std::error_code& error);

} // namespace mud
