// Downloads a configure makes itself. Rules: docs/contracts/interception.md, "Downloads during a
// configure".
#include "deps/downloads.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <random>
#include <system_error>
#include <tuple>
#include <utility>

#include "deps/plan.hpp"
#include "nlohmann/json.hpp"
#include "util/credentials.hpp"
#include "util/fetch.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/signs.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

// The keywords of file(DOWNLOAD) that may follow the URL in place of a destination.
bool is_download_keyword(std::string_view arg) {
  for (const std::string_view keyword :
       {"INACTIVITY_TIMEOUT", "LOG", "SHOW_PROGRESS", "STATUS", "TIMEOUT", "USERPWD",
        "HTTPHEADER", "NETRC", "NETRC_FILE", "EXPECTED_HASH", "EXPECTED_MD5", "TLS_VERIFY",
        "TLS_VERSION", "TLS_CAINFO", "RANGE_START", "RANGE_END"}) {
    if (arg == keyword) {
      return true;
    }
  }
  return false;
}

// One record of a trace: the command in lower case, its arguments, where it ran.
struct Traced {
  std::string cmd;
  std::vector<std::string> args;
  fs::path file;
  std::size_t line = 0;
  std::size_t frame = 0;
};

std::optional<Traced> parse_record(std::string_view text) {
  const nlohmann::json record = nlohmann::json::parse(text, nullptr, false);
  if (!record.is_object()) {
    return std::nullopt;
  }
  const auto cmd = record.find("cmd");
  const auto args = record.find("args");
  if (cmd == record.end() || !cmd->is_string() || args == record.end() || !args->is_array()) {
    return std::nullopt;
  }
  Traced traced;
  traced.cmd = lower(cmd->get<std::string>());
  for (const nlohmann::json& arg : *args) {
    traced.args.push_back(arg.is_string() ? arg.get<std::string>() : std::string());
  }
  if (const auto file = record.find("file"); file != record.end() && file->is_string()) {
    traced.file = fs::path(file->get<std::string>());
  }
  // The depth across every file and directory of the configure, where the trace has it.
  for (const auto& [key, field] : {std::pair{"line", &traced.line}, {"frame", &traced.frame},
                                   {"global_frame", &traced.frame}}) {
    if (const auto it = record.find(key); it != record.end() && it->is_number_unsigned()) {
      *field = it->get<std::size_t>();
    }
  }
  return traced;
}

// What a FetchContent_Declare or a direct FetchContent_Populate names after the name: the
// source, as a Download's populate fields.
Download declared_source(const std::vector<std::string>& given) {
  // The arguments as the command reads them: CPM.cmake passes the details as one quoted list
  // (`FetchContent_Declare(${name} "${ARGN}")`), which FetchContent splits.
  std::vector<std::string> args;
  for (const std::string& arg : given) {
    std::size_t start = 0;
    while (true) {
      const std::size_t end = arg.find(';', start);
      args.push_back(arg.substr(start, end == std::string::npos ? std::string::npos : end - start));
      if (end == std::string::npos) {
        break;
      }
      start = end + 1;
    }
  }
  Download source;
  for (std::size_t i = 1; i + 1 < args.size(); ++i) {
    const std::string& key = args[i];
    const std::string& value = args[i + 1];
    if ((key == "GIT_REPOSITORY" || key == "URL") && source.url.empty()) {
      source.url = without_credentials(value);
      source.git = key == "GIT_REPOSITORY";
    } else if (key == "GIT_TAG") {
      source.ref = deps::declared_ref(value);
    } else if (key == "URL_HASH") {
      source.hash = value;
    } else if (key == "URL_MD5") {
      source.hash = "MD5=" + value;
    } else if (key == "SOURCE_SUBDIR") {
      source.subdir = value;
    }
  }
  return source;
}

std::optional<Download> parse_download(const Traced& traced) {
  if (traced.cmd != "file" || traced.args.size() < 2 || traced.args[0] != "DOWNLOAD") {
    return std::nullopt;
  }
  const std::vector<std::string>& values = traced.args;
  Download download;
  download.url = values[1];
  if (lower(download.url).starts_with("file://")) {
    return std::nullopt;
  }
  if (values.size() > 2 && !is_download_keyword(values[2])) {
    const fs::path destination(values[2]);
    if (destination.is_absolute()) {
      download.destination = destination;
    }
  }
  for (std::size_t i = 2; i + 1 < values.size(); ++i) {
    if (values[i] == "EXPECTED_HASH") {
      download.hash = values[i + 1];
    } else if (values[i] == "EXPECTED_MD5") {
      download.hash = "MD5=" + values[i + 1];
    }
  }
  download.from = traced.file;
  download.line = traced.line;
  return download;
}

bool is_cmake_file(const fs::path& path) {
  const std::string name = lower(path.filename().string());
  return name == "cmakelists.txt" || name.ends_with(".cmake");
}

std::string place(const Download& download, const fs::path& base) {
  return download_place(download, base);
}

} // namespace

std::string download_place(const Download& download, const fs::path& base) {
  std::error_code ignored;
  return generic_relative(fs::weakly_canonical(download.from, ignored),
                          fs::weakly_canonical(base, ignored)) +
         ":" + std::to_string(download.line);
}

std::vector<std::string> trace_arguments(const fs::path& trace) {
  return {"--trace-expand", "--trace-format=json-v1", "--trace-redirect=" + trace.generic_string()};
}

std::vector<Download> traced_downloads(std::string_view trace,
                                       const std::vector<fs::path>& source_roots,
                                       const fs::path& build_dir) {
  std::vector<Download> out;
  std::map<std::string, Download> declared; // FetchContent name, lower case -> its source
  // The call at each frame, outermost first: file, line, command in lower case.
  std::vector<std::tuple<fs::path, std::size_t, std::string>> stack;
  std::error_code ignored;
  std::vector<fs::path> roots;
  for (const fs::path& root : source_roots) {
    roots.push_back(fs::weakly_canonical(root, ignored));
  }
  std::size_t start = 0;
  while (start < trace.size()) {
    std::size_t end = trace.find('\n', start);
    if (end == std::string_view::npos) {
      end = trace.size();
    }
    const std::string_view text = trace.substr(start, end - start);
    start = end + 1;
    auto traced = parse_record(text);
    if (!traced || traced->frame == 0) {
      continue;
    }
    stack.resize(traced->frame);
    stack.back() = {traced->file, traced->line, traced->cmd};
    if (auto download = parse_download(*traced)) {
      out.push_back(std::move(*download));
    } else if (traced->cmd == "fetchcontent_declare" && !traced->args.empty()) {
      // The first declaration of a name is the one FetchContent keeps.
      declared.emplace(lower(traced->args.front()), declared_source(traced->args));
    } else if (traced->cmd == "fetchcontent_populate" && !traced->args.empty()) {
      Download populate;
      if (traced->args.size() > 1) {
        populate = declared_source(traced->args);
        populate.direct = true;
      } else if (const auto it = declared.find(lower(traced->args.front()));
                 it != declared.end()) {
        populate = it->second;
      }
      // A file:// URL is stopped too: FETCHCONTENT_FULLY_DISCONNECTED populates nothing.
      populate.populate = traced->args.front();
      populate.from = traced->file;
      populate.line = traced->line;
      populate.cpm = std::any_of(stack.begin(), stack.end(), [](const auto& frame) {
        return std::get<2>(frame) == "cpmaddpackage";
      });
      // The CPMAddPackage call, else the innermost call in the source's own files: not the line
      // of CPM.cmake or FetchContent that does it.
      for (auto it = stack.rbegin(); populate.cpm && it != stack.rend(); ++it) {
        if (std::get<2>(*it) == "cpmaddpackage") {
          populate.from = std::get<0>(*it);
          populate.line = std::get<1>(*it);
          break;
        }
      }
      for (auto it = stack.rbegin(); !populate.cpm && it != stack.rend(); ++it) {
        const fs::path& file = std::get<0>(*it);
        if (std::any_of(roots.begin(), roots.end(),
                        [&](const fs::path& root) { return resolves_inside(file, root); }) &&
            (build_dir.empty() || !resolves_inside(file, build_dir))) {
          populate.from = file;
          populate.line = std::get<1>(*it);
          break;
        }
      }
      out.push_back(std::move(populate));
    }
  }
  return out;
}

bool mentions_download(const fs::path& root) {
  std::error_code error;
  fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, error);
  for (const fs::recursive_directory_iterator end; !error && it != end; it.increment(error)) {
    const fs::path& path = it->path();
    if (it->is_directory(error)) {
      const std::string name = path.filename().string();
      if (name == ".git" || name == names::project_dir ||
          fs::exists(path / "CMakeCache.txt", error)) {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (!is_cmake_file(path)) {
      continue;
    }
    if (const auto text = read_file(path);
        text && (text->find("DOWNLOAD") != std::string::npos ||
                 lower(*text).find("fetchcontent_populate") != std::string::npos)) {
      return true;
    }
  }
  return false;
}

bool can_provide(const Download& download, const fs::path& build_dir) {
  return download.populate.empty() && deps::parse_url_hash(download.hash).has_value() &&
         !download.destination.empty() &&
         resolves_inside(download.destination, build_dir);
}

Result<std::string> file_hash(const fs::path& cmake, const fs::path& file,
                              std::string_view algorithm) {
  if (algorithm == "SHA256") {
    return sha256_file(file);
  }
  const fs::path script = file.parent_path() / (file.filename().string() + ".hash.cmake");
  if (auto written = write_file(script, "file(${ALGORITHM} \"${FILE}\" hash)\n"
                                        "message(\"${hash}\")\n");
      !written) {
    return std::unexpected(written.error());
  }
  Command command;
  command.program = cmake;
  command.args = {"-DALGORITHM=" + std::string(algorithm), "-DFILE=" + file.generic_string(),
                  "-P", script.generic_string()};
  auto computed = capture(command);
  std::error_code ignored;
  fs::remove(script, ignored);
  if (!computed) {
    return std::unexpected(computed.error());
  }
  std::string hash = computed->err;
  while (!hash.empty() && (hash.back() == '\n' || hash.back() == '\r')) {
    hash.pop_back();
  }
  if (computed->exit_code != 0) {
    return fail("cannot compute the " + std::string(algorithm) + " of " + file.string() + ": " +
                hash);
  }
  return lower(hash);
}

namespace {

// Downloads what `hash` names to `cached`, which is replaced only by content that has it.
Result<void> fetch_download(const Download& download, const deps::UrlHash& hash,
                            const fs::path& cached, const fs::path& cmake) {
  std::error_code error;
  status("Downloading", download.url);
  fs::path fetched = cached;
  fetched += ".part" + std::to_string(std::random_device{}());
  if (auto got = mud::download(download.url, fetched); !got) {
    return std::unexpected(got.error());
  }
  auto actual = file_hash(cmake, fetched, hash.algorithm);
  if (!actual || *actual != hash.hex) {
    fs::remove(fetched, error);
    if (!actual) {
      return std::unexpected(actual.error());
    }
    return fail("what it gives does not have the " + hash.algorithm + " the project "
                    "expects: expected " + hash.hex + ", found " + *actual,
                "check the URL and the hash the project gives for it");
  }
  rename_path(fetched, cached, error);
  if (error) {
    const std::string why = os_message(error);
    fs::remove(fetched, error);
    // Another process may have put the same file there, and Windows keeps it while it is read.
    const auto theirs = file_hash(cmake, cached, hash.algorithm);
    if (!theirs || *theirs != hash.hex) {
      return fail("cannot write " + cached.string() + ": " + why);
    }
  }
  return {};
}

} // namespace

Result<void> provide_download(const Download& download, const fs::path& home,
                              const fs::path& cmake) {
  const auto hash = deps::parse_url_hash(download.hash);
  if (!hash) {
    return fail("cannot check the download " + download.url + " against " +
                ticked(download.hash));
  }
  const fs::path folder = home / "downloads";
  const fs::path cached = folder / (lower(hash->algorithm) + "-" + hash->hex);
  std::error_code error;
  fs::create_directories(download.destination.parent_path(), error);
  // What an earlier build kept may have been cut short or changed since: what is given is checked
  // each time, and fetched again when it is not what the hash says.
  for (const bool kept : {true, false}) {
    if (kept && !fs::is_regular_file(cached, error)) {
      continue;
    }
    if (!kept) {
      if (auto fetched = fetch_download(download, *hash, cached, cmake); !fetched) {
        return fetched;
      }
    }
    // CMake left an empty file where the stopped download was to go.
    fs::copy_file(cached, download.destination, fs::copy_options::overwrite_existing, error);
    if (error) {
      return fail("cannot copy " + cached.string() + " to " + download.destination.string() +
                  ": " + os_message(error));
    }
    if (!kept) {
      break; // checked as it was fetched
    }
    const auto actual = file_hash(cmake, download.destination, hash->algorithm);
    if (actual && *actual == hash->hex) {
      break;
    }
  }
  return {};
}

bool populate_unsatisfied(std::string_view output) {
  return output.find("FETCHCONTENT_FULLY_DISCONNECTED is set to true, which requires the") !=
         std::string_view::npos;
}

std::string cpm_source_variable(std::string_view name) {
  return "CPM_" + std::string(name) + "_SOURCE";
}

std::string source_dir_variable(std::string_view name) {
  std::string upper(name);
  std::transform(upper.begin(), upper.end(), upper.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return "FETCHCONTENT_SOURCE_DIR_" + upper;
}

namespace {

// The first of the downloads `stopped`, its place, and how many there were besides.
std::string stopped_text(const std::vector<Download>& stopped, const fs::path& base) {
  const Download& first = stopped.front();
  std::string message;
  if (!first.populate.empty()) {
    message += ticked(first.populate) + " with FetchContent_Populate" +
               (first.url.empty() ? std::string() : " from " + first.url);
  } else {
    message += first.url;
  }
  message += ", at " + place(first, base);
  if (stopped.size() > 1) {
    message += ", and " + std::to_string(stopped.size() - 1) + " more";
  }
  return message;
}

} // namespace

Error stopped_download_error(std::string_view name, const std::vector<Download>& stopped,
                             const fs::path& base, const fs::path& build_dir, bool dependency) {
  const Download& first = stopped.front();
  std::string message = "configuring " + ticked(name) +
                        " failed, and mud stopped a download it made: " + stopped_text(stopped, base);
  const std::string options_where =
      dependency ? "its `options` in mud.toml, under [dependencies] or [overrides]"
                 : "[cmake] options in mud.toml, and add the library it uses with mud add";
  if (!first.populate.empty()) {
    std::string help = first.url.empty()
                           ? "configures run offline, and mud gives FetchContent_Populate the "
                             "source its FetchContent_Declare names, which this one has none of: "
                           : "configures run offline, and mud gives FetchContent_Populate the "
                             "source a FetchContent_Declare names, but not one the call names "
                             "itself, for which CMake has no way to be handed a folder: ";
    help += dependency ? "pin a source for " + ticked(first.populate) + " with `vendor` in " +
                             ticked(name) + "'s entry in mud.toml, or set an option of it in "
                             "its `options` that uses an installed copy"
                       : "look for an option of " + ticked(name) + " that uses an installed copy "
                         "of " + ticked(first.populate) + ", and set it in " + options_where;
    return Error{std::move(message), std::move(help), exit_failure};
  }
  std::string why;
  if (first.hash.empty()) {
    why = "configures run offline, and mud fetches a download itself only when the project "
          "gives its hash (EXPECTED_HASH), which this one does not";
  } else if (!deps::parse_url_hash(first.hash)) {
    why = "configures run offline, and mud fetches a download itself only when it can check "
          "its hash, which it cannot for " + ticked(first.hash);
  } else {
    why = "configures run offline, and mud fetches a download itself only into the build "
          "folder, " + build_dir.generic_string() + ", where this one does not go";
  }
  return Error{std::move(message),
               why + ": look for an option of " + ticked(name) +
                   " that uses an installed copy of what it downloads, or turns that off, and "
                   "set it in " + options_where,
               exit_failure};
}

bool failure_follows(const Download& download, std::string_view output) {
  if (!download.populate.empty()) {
    return true;
  }
  // The text of CMake's error messages, in lower case: each its `CMake Error` line, the
  // indented lines of the message and its call stack, and the empty lines between them. What
  // follows (the output of a sub-build, the next message) is not the error's.
  std::string errors;
  bool in_error = false;
  for (std::size_t start = 0; start < output.size();) {
    const std::size_t end = std::min(output.find('\n', start), output.size());
    std::string_view line = output.substr(start, end - start);
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line.starts_with(signs::cmake_error)) {
      in_error = true;
    } else if (!line.empty() && !line.starts_with(' ') && !line.starts_with('\t') &&
               !line.starts_with("Call Stack")) {
      in_error = false;
    }
    if (in_error) {
      errors += lower(line);
      errors += '\n';
    }
    start = end + 1;
  }
  if (errors.empty() || errors.find("download") != std::string::npos ||
      (!download.url.empty() && errors.find(lower(download.url)) != std::string::npos) ||
      (!download.destination.empty() &&
       errors.find(lower(download.destination.generic_string())) != std::string::npos)) {
    return true;
  }
  // "<file>:<line>" as CMake writes a place, relative or not, and not the start of a longer line
  // number.
  const std::string at = lower(download.from.filename().string()) + ":" +
                         std::to_string(download.line);
  for (std::size_t found = errors.find(at); found != std::string::npos;
       found = errors.find(at, found + 1)) {
    const std::size_t after = found + at.size();
    if (after >= errors.size() || !std::isdigit(static_cast<unsigned char>(errors[after]))) {
      return true;
    }
  }
  return false;
}

Result<DownloadOutcome>
handle_downloads(std::string_view name, const std::vector<fs::path>& source_roots,
                 const fs::path& build_dir,
                 const fs::path& base, bool dependency, std::string_view output,
                 std::vector<Download>& provided, const std::set<std::string>& populated,
                 const std::function<Result<int>(const std::vector<std::string>&)>& traced,
                 const fs::path& home, const fs::path& cmake) {
  if (std::none_of(source_roots.begin(), source_roots.end(), mentions_download)) {
    return DownloadOutcome{};
  }
  const fs::path trace = build_dir / "mud-trace.json";
  auto ran = traced(trace_arguments(trace));
  if (!ran) {
    return std::unexpected(ran.error());
  }
  const std::string text = read_file(trace).value_or("");
  std::error_code ignored;
  fs::remove(trace, ignored);

  DownloadOutcome outcome;
  std::vector<Download> stopped;
  for (const Download& download : traced_downloads(text, source_roots, build_dir)) {
    if (!download.populate.empty()) {
      // Answered already: CMake took the folder it was given.
      if (populated.contains(lower(download.populate))) {
        continue;
      }
      if ((download.direct && !download.cpm) || download.url.empty()) {
        stopped.push_back(download);
      } else if (std::none_of(outcome.populate.begin(), outcome.populate.end(),
                              [&](const Download& seen) {
                                return lower(seen.populate) == lower(download.populate);
                              })) {
        outcome.populate.push_back(download);
      }
      continue;
    }
    // Given before: CMake found it and did not download it. Compared as the paths resolve, as
    // CMake may name the build folder by another path than mud; a download given again would
    // make every pass retry.
    const fs::path destination = fs::weakly_canonical(download.destination, ignored);
    if (std::any_of(provided.begin(), provided.end(), [&](const Download& given) {
          return fs::weakly_canonical(given.destination, ignored) == destination;
        })) {
      continue;
    }
    if (!can_provide(download, build_dir)) {
      if (failure_follows(download, output)) {
        stopped.push_back(download);
      }
      continue;
    }
    if (auto given = provide_download(download, home, cmake); !given) {
      Error error = given.error();
      error.message = ticked(name) + " downloads " + download.url + " at " +
                      place(download, base) + ", and " + error.message;
      return std::unexpected(std::move(error));
    }
    provided.push_back(download);
    outcome.retry = true;
  }
  if (!outcome.retry && outcome.populate.empty() && !stopped.empty()) {
    outcome.stopped = stopped_text(stopped, base);
    outcome.error = stopped_download_error(name, stopped, base, build_dir, dependency);
  }
  return outcome;
}

} // namespace mud
