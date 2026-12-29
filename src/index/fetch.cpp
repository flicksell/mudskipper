// Where the index comes from and how the local copy of it is refreshed. Rules:
// docs/contracts/index.md, "Where it comes from".
#include <algorithm>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "index/index.hpp"
#include "source/source.hpp"
#include "util/credentials.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/update.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// <home>/index/<key16>: the copies fetched from one source.
//   current      the name of the folder in use, a commit
//   attempted    written whenever a refresh is tried; its time says when
//   newer        written when the newest index needs a newer mud and that was said: note_of
//   <commit>/    what mud reads of the source's folder at that commit, at its paths
fs::path source_folder(const fs::path& home, const IndexSource& source) {
  const std::string key = sha256_hex(source.url + "#" + source.branch + ":" + source.dir);
  return home / "index" / key.substr(0, 16);
}

// `text`, which begins with a git repository, with a relative local path made absolute: it means
// another repository in another folder. As git reads it, `https://...` and `host:path` are no
// paths: they have a `:` before the first `/`, and it is not a drive's.
std::string with_absolute_path(std::string_view text) {
  const std::string_view url = text.substr(0, text.find('#'));
  const std::size_t colon = url.find(':');
  const fs::path path(url);
  const bool remote = colon != std::string_view::npos && colon < url.find('/') &&
                      !path.has_root_name();
  std::error_code error;
  if (url.empty() || remote || path.has_root_directory()) {
    return std::string(text);
  }
  const fs::path absolute = fs::absolute(path, error);
  if (error) {
    return std::string(text);
  }
  return absolute.lexically_normal().generic_string() + std::string(text.substr(url.size()));
}

std::string describe(const IndexSource& source) {
  std::string text = without_credentials(source.url);
  if (!source.branch.empty() || !source.dir.empty()) {
    text += " (" + (source.branch.empty() ? std::string("default branch") : source.branch) +
            (source.dir.empty() ? "" : ", " + source.dir) + ")";
  }
  return text;
}

std::optional<fs::file_time_type> modified(const fs::path& path) {
  std::error_code error;
  const fs::file_time_type time = fs::last_write_time(path, error);
  if (error) {
    return std::nullopt;
  }
  return time;
}

// The commit folder `current` names, when it exists.
std::optional<std::string> current_commit(const fs::path& folder) {
  auto text = read_file(folder / "current");
  if (!text) {
    return std::nullopt;
  }
  std::string commit = text->substr(0, text->find_first_of("\r\n"));
  std::error_code error;
  if (commit.empty() || commit.find_first_of("/\\.") != std::string::npos ||
      !fs::is_directory(folder / commit, error)) {
    return std::nullopt;
  }
  return commit;
}

// The number of libraries of the copy in `dir`, which loaded when it was fetched.
std::size_t count_libraries(const fs::path& dir) {
  std::size_t count = 0;
  std::error_code error;
  for (fs::directory_iterator it(dir / "libraries", error), end; !error && it != end;
       it.increment(error)) {
    std::error_code entry_error;
    count += fs::is_regular_file(it->path() / library_file, entry_error) ? 1 : 0;
  }
  return count;
}

// What `newer` holds once it was said that the newest index has format `number`. Another mud says it
// again, and so does this one of another number.
std::string note_of(int number) {
  return std::to_string(number) + " " + MUD_VERSION + "\n";
}

// The format of the index in `dir`, as fetched. Read before anything else of it, which a newer
// format may lay out in another way.
Result<int> format_in(const fs::path& dir) {
  std::error_code error;
  if (!fs::exists(dir / format_file, error)) {
    return 1;
  }
  auto text = read_file(dir / format_file);
  if (!text) {
    return std::unexpected(text.error());
  }
  return parse_index_format(*text);
}

std::string random_suffix() {
  std::random_device random;
  return std::to_string(random()) + std::to_string(random());
}

} // namespace

Result<IndexSource> parse_index_source(std::string_view text) {
  const std::string variable(names::env_index);
  const auto invalid = [&](const std::string& why) {
    return fail("invalid " + variable + " " + ticked(text) + ": " + why,
                "write a git repository, then optionally `#<branch>:<folder>`, as in " +
                    ticked(names::default_index) + ", or `" +
                    std::string(names::builtin_index) + "` for the index inside " +
                    std::string(names::tool));
  };
  IndexSource source;
  const std::string absolute = with_absolute_path(text);
  text = absolute;
  const std::size_t hash = text.find('#');
  source.url = std::string(text.substr(0, hash));
  if (source.url.empty()) {
    return invalid("no repository");
  }
  if (hash != std::string_view::npos) {
    const std::string_view rest = text.substr(hash + 1);
    const std::size_t colon = rest.find(':');
    source.branch = std::string(rest.substr(0, colon));
    if (colon != std::string_view::npos) {
      std::string_view dir = rest.substr(colon + 1);
      while (dir.ends_with('/')) {
        dir.remove_suffix(1);
      }
      source.dir = std::string(dir);
    }
  }
  if (source.branch.find_first_of(" \t:") != std::string::npos) {
    return invalid("the branch " + ticked(source.branch) + " is not a branch name");
  }
  if (!source.dir.empty()) {
    std::string_view rest = source.dir;
    while (true) {
      const std::string_view part = rest.substr(0, rest.find('/'));
      if (part.empty() || part == "." || part == ".." ||
          part.find('\\') != std::string_view::npos) {
        return invalid("the folder must be a relative path with `/` and no `.` or `..` part");
      }
      if (part.size() == rest.size()) {
        break;
      }
      rest.remove_prefix(part.size() + 1);
    }
  }
  return source;
}

Result<std::optional<IndexSource>> index_source() {
  if (const auto registry = get_env(names::env_registry); registry && !registry->empty()) {
    return std::nullopt;
  }
  const auto value = get_env(names::env_index);
  if (value && *value == names::builtin_index) {
    return std::nullopt;
  }
  auto source = parse_index_source(value && !value->empty() ? *value : names::default_index);
  if (!source) {
    return std::unexpected(source.error());
  }
  return std::optional<IndexSource>(std::move(*source));
}

std::string trusted_index() {
  if (const auto registry = get_env(names::env_registry); registry && !registry->empty()) {
    return {};
  }
  const std::string value = get_env(names::env_index).value_or("");
  return value.empty() || value == names::builtin_index ? std::string(names::default_index)
                                                        : with_absolute_path(value);
}

std::optional<fs::path> fetched_index_dir(const IndexSource& source) {
  auto home = home_dir();
  if (!home) {
    return std::nullopt;
  }
  const fs::path folder = source_folder(*home, source);
  const auto commit = current_commit(folder);
  if (!commit) {
    return std::nullopt;
  }
  return folder / *commit;
}

IndexOrigin index_origin(const Index& index) {
  IndexOrigin origin;
  if (const auto registry = get_env(names::env_registry); registry && !registry->empty()) {
    origin.kind = IndexOrigin::Kind::registry;
    origin.where = *registry;
    return origin;
  }
  const auto source = index_source();
  auto home = home_dir();
  if (!source || !*source || !home) {
    return origin;
  }
  const fs::path folder = source_folder(*home, **source);
  if (const auto commit = current_commit(folder)) {
    if (!index.fetched) {
      origin.passed_over = true;
      return origin;
    }
    origin.kind = IndexOrigin::Kind::fetched;
    origin.where = describe(**source);
    origin.commit = *commit;
    origin.fetched_at = modified(folder / "current");
  }
  return origin;
}

bool refresh_due(IndexRefresh when, std::optional<fs::file_time_type> last_attempt,
                 fs::file_time_type now) {
  if (when == IndexRefresh::always || !last_attempt) {
    return true;
  }
  // A time in the future is a clock that was wrong: it says nothing about the copy's age.
  return *last_attempt > now || now - *last_attempt >= index_refresh_interval;
}

namespace {

// That a refresh of this process found it, which is noted only when it is said.
bool found_newer = false;

// Notes in `folder` that it was said that the newest index has format `number`.
void note_newer(const fs::path& folder, int number) {
  (void)write_file(folder / "newer", note_of(number)); // else it is said again
}

} // namespace

bool newer_index_waits() {
  if (found_newer) {
    return true;
  }
  const auto source = index_source();
  const auto home = home_dir();
  if (!source || !*source || !home) {
    return false;
  }
  const auto note = read_file(source_folder(*home, **source) / "newer");
  return note && note->ends_with(note_of(0).substr(1));
}

namespace {

// update_index; `newer` is set to the format of the newest index when this mud does not read it.
Result<FetchedIndex> fetch_newest(int& newer) {
  auto source = index_source();
  if (!source) {
    return std::unexpected(source.error());
  }
  if (!*source) {
    const auto registry = get_env(names::env_registry);
    if (registry && !registry->empty()) {
      return fail("nothing to update: " + std::string(names::env_registry) +
                      " replaces the index",
                  "unset " + std::string(names::env_registry) + " to use the fetched index",
                  exit_usage);
    }
    return fail("nothing to update: " + std::string(names::env_index) + " is `" +
                    std::string(names::builtin_index) + "`, the index inside " +
                    std::string(names::tool),
                "unset " + std::string(names::env_index) + " to fetch the index from " +
                    std::string(names::default_index),
                exit_usage);
  }
  auto home = home_dir();
  if (!home) {
    return std::unexpected(home.error());
  }
  const fs::path folder = source_folder(*home, **source);
  const fs::file_time_type asked = fs::file_time_type::clock::now();
  auto lock = lock_file(*home / "locks" / ("index-" + folder.filename().string() + ".lock"), [] {
    status("Waiting", "for another " + std::string(names::tool) +
                          " process to update the index");
  });
  if (!lock) {
    return std::unexpected(lock.error());
  }
  // Another process put a copy in place while this one waited: it is as new as a fetch now. One
  // that failed wrote `attempted` only.
  if (const auto fetched = modified(folder / "current"); fetched && *fetched >= asked) {
    if (const auto commit = current_commit(folder)) {
      return FetchedIndex{*commit, count_libraries(folder / *commit)};
    }
  }
  if (auto stamped = write_file(folder / "attempted", ""); !stamped) {
    return std::unexpected(stamped.error());
  }

  status("Updating", "index from " + describe(**source));
  const fs::path fetched = folder / ("fetch-" + random_suffix());
  const auto fetch_failed = [&](const Error& error) -> std::unexpected<Error> {
    std::error_code ignored;
    fs::remove_all(fetched, ignored);
    return std::unexpected(error);
  };
  auto commit = fetch_git_folder((*source)->url, (*source)->branch, (*source)->dir,
                                 index_read_patterns(), index_leads_through, fetched);
  if (!commit) {
    return std::unexpected(commit.error());
  }
  const auto unusable = [&](const Error& error) {
    return fetch_failed(Error{"cannot use the index fetched from " + (*source)->url + " at " +
                                  commit->substr(0, 10) + ": " + error.message,
                              "the index may need a newer " + std::string(names::tool) +
                                  "; the copy in use stays",
                              exit_failure});
  };
  const auto format = format_in(fetched);
  if (!format) {
    return unusable(format.error());
  }
  if (*format > index_format) {
    newer = *format;
    found_newer = true;
    return fetch_failed(Error{"the newest index needs a newer " + std::string(names::tool) +
                                  ", and this one goes on with the index it has",
                              "to update " + std::string(names::tool) + ": " + how_to_update(),
                              exit_failure});
  }
  auto files = read_index_dir(fetched, "the fetched index");
  if (!files) {
    return unusable(files.error());
  }
  const auto index = read_fetched_index(*files);
  if (!index) {
    return unusable(index.error());
  }
  const std::size_t libraries = index->libraries().size();
  if (libraries == 0) {
    return unusable(
        Error{"it holds no libraries/<name>/" + std::string(library_file), {}, exit_failure});
  }

  // The new copy is written beside the others and then named in `current`, so that a process
  // reading the index meanwhile reads one copy or the other, whole.
  std::error_code error;
  // The same commit is written again only when the copy of it is not what was fetched.
  const fs::path target = folder / *commit;
  const auto kept = read_index_dir(target, "the fetched index");
  if (!kept || *kept != *files) {
    const fs::path staging = folder / (*commit + ".tmp-" + random_suffix());
    for (const IndexFile& file : *files) {
      if (auto written = write_file(staging / file.name, file.text); !written) {
        fs::remove_all(staging, error);
        return fetch_failed(written.error());
      }
    }
    fs::remove_all(target, error);
    rename_path(staging, target, error);
    if (error) {
      fs::remove_all(staging, error);
      if (!fs::is_directory(target, error)) {
        return fetch_failed(Error{"cannot write the index to " + target.string(), {},
                                  exit_failure});
      }
    }
  }
  const std::optional<std::string> previous = current_commit(folder);
  if (auto written = write_file(folder / "current", *commit + "\n"); !written) {
    return fetch_failed(written.error());
  }
  fs::remove(folder / "newer", error);
  found_newer = false;
  // Keep the copy that was in use, which a process may be reading still; drop older ones.
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    const std::string name = it->path().filename().string();
    std::error_code is_dir_error;
    if (it->is_directory(is_dir_error) && name != *commit && (!previous || name != *previous)) {
      std::error_code ignored;
      fs::remove_all(it->path(), ignored);
    }
  }
  return FetchedIndex{*commit, libraries};
}

} // namespace

Result<FetchedIndex> update_index() {
  int newer = 0;
  auto updated = fetch_newest(newer);
  if (const auto source = index_source(); newer != 0 && source && *source) {
    if (const auto home = home_dir()) {
      note_newer(source_folder(*home, **source), newer); // the error says it
    }
  }
  return updated;
}

bool refresh_index(IndexRefresh when) {
  auto source = index_source();
  if (!source || !*source) {
    return false; // an invalid MUD_INDEX is reported when the index is loaded
  }
  auto home = home_dir();
  if (!home) {
    return false;
  }
  const fs::path folder = source_folder(*home, **source);
  if (!refresh_due(when, modified(folder / "attempted"), fs::file_time_type::clock::now())) {
    return false;
  }
  int newer = 0;
  auto updated = fetch_newest(newer);
  if (updated) {
    return true;
  }
  if (newer == 0) {
    warning(updated.error().message);
    return false;
  }
  const auto said = read_file(folder / "newer");
  if (!said || *said != note_of(newer)) {
    warning(updated.error().message + "; " + updated.error().help);
    if (verbosity() != Verbosity::quiet) {
      note_newer(folder, newer);
    }
  }
  return false;
}

} // namespace mud
