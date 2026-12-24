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

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// <home>/index/<key16>: the copies fetched from one source.
//   current      the name of the folder in use, a commit
//   attempted    written whenever a refresh is tried; its time says when
//   <commit>/    the `*.toml` files of the source's folder at that commit, and its installs.txt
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

std::size_t count_entries(const fs::path& dir) {
  std::size_t count = 0;
  std::error_code error;
  for (fs::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
    if (it->path().filename().string().ends_with(".toml")) {
      ++count;
    }
  }
  return count;
}

// Every `*.toml` file directly in `dir`, by file name, after checking that together they load
// as an index.
Result<std::vector<std::pair<std::string, std::string>>> checked_files(const fs::path& dir) {
  std::vector<std::pair<std::string, std::string>> files;
  std::vector<IndexEntry> entries;
  std::error_code error;
  std::vector<fs::path> paths;
  for (fs::directory_iterator it(dir, error), end; !error && it != end; it.increment(error)) {
    std::error_code entry_error;
    if (it->is_regular_file(entry_error) && !entry_error &&
        it->path().filename().string().ends_with(".toml")) {
      paths.push_back(it->path());
    }
  }
  if (error) {
    return fail("cannot read " + dir.string() + ": " + os_message(error));
  }
  std::sort(paths.begin(), paths.end());
  for (const fs::path& path : paths) {
    auto text = read_file(path);
    if (!text) {
      return std::unexpected(text.error());
    }
    const std::string name = path.filename().string();
    auto entry = read_index_entry(*text, name);
    if (!entry) {
      return std::unexpected(entry.error());
    }
    entries.push_back(std::move(*entry));
    files.emplace_back(name, std::move(*text));
  }
  if (files.empty()) {
    return fail("it holds no index files");
  }
  if (auto index = make_index(std::move(entries)); !index) {
    return std::unexpected(index.error());
  }
  return files;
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

Result<FetchedIndex> update_index() {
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
      return FetchedIndex{*commit, count_entries(folder / *commit)};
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
  auto commit = fetch_git_folder((*source)->url, (*source)->branch, (*source)->dir, fetched);
  if (!commit) {
    return std::unexpected(commit.error());
  }
  auto files = checked_files(fetched);
  if (!files) {
    return fetch_failed(Error{"cannot use the index fetched from " + (*source)->url + " at " +
                                  commit->substr(0, 10) + ": " + files.error().message,
                              "the index may need a newer " + std::string(names::tool) +
                                  "; the copy in use stays",
                              exit_failure});
  }
  std::optional<std::string> installs;
  std::error_code error;
  if (fs::is_regular_file(fetched / installs_file, error)) {
    auto text = read_file(fetched / installs_file);
    if (!text) {
      return fetch_failed(text.error());
    }
    installs = std::move(*text);
  }

  // The new copy is written beside the others and then named in `current`, so that a process
  // reading the index meanwhile reads one copy or the other, whole.
  const fs::path target = folder / *commit;
  if (!fs::is_directory(target, error)) {
    const fs::path staging = folder / (*commit + ".tmp-" + random_suffix());
    for (const auto& [name, text] : *files) {
      if (auto written = write_file(staging / name, text); !written) {
        fs::remove_all(staging, error);
        return fetch_failed(written.error());
      }
    }
    rename_path(staging, target, error);
    if (error) {
      fs::remove_all(staging, error);
      if (!fs::is_directory(target, error)) {
        return fetch_failed(Error{"cannot write the index to " + target.string(), {},
                                  exit_failure});
      }
    }
  }
  if (installs) {
    // A copy of this commit that an older mud fetched has none.
    if (auto written = write_file_if_changed(target / installs_file, *installs); !written) {
      return fetch_failed(written.error());
    }
  }
  const std::optional<std::string> previous = current_commit(folder);
  if (auto written = write_file(folder / "current", *commit + "\n"); !written) {
    return fetch_failed(written.error());
  }
  // Keep the copy that was in use, which a process may be reading still; drop older ones.
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    const std::string name = it->path().filename().string();
    std::error_code is_dir_error;
    if (it->is_directory(is_dir_error) && name != *commit && (!previous || name != *previous)) {
      std::error_code ignored;
      fs::remove_all(it->path(), ignored);
    }
  }
  return FetchedIndex{*commit, files->size()};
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
  auto updated = update_index();
  if (!updated) {
    warning(updated.error().message);
    return false;
  }
  return true;
}

} // namespace mud
