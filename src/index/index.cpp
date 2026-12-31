// Index assembly, loading, URL normalisation and the name map. Rules: docs/contracts/index.md.
#include "index/index.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"
#include "util/embedded.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/suggest.hpp"
#include "util/update.hpp"

namespace mud {
namespace {

bool is_digit(char c) { return c >= '0' && c <= '9'; }

// The ref_prefix of an entry's tag or branch; empty for one pinned by commit only.
std::string entry_ref_prefix(const Pin& source) {
  return source.ref_kind == "tag" || source.ref_kind == "branch" ? ref_prefix(source.ref)
                                                                 : std::string();
}

std::string ascii_lower(std::string_view text) {
  std::string lower(text);
  for (char& c : lower) {
    if (c >= 'A' && c <= 'Z') {
      c = static_cast<char>(c - 'A' + 'a');
    }
  }
  return lower;
}

constexpr std::string_view embedded_index = "index/"; // the copy inside the binary

// What the files that mud reads of an index may hold together, some fifty times what they do: all
// of them are read whenever an index is loaded.
constexpr std::uintmax_t largest_index = 64 * 1024 * 1024;

constexpr std::string_view archive_suffixes[] = {".tar",    ".tar.gz", ".tgz",    ".tar.bz2",
                                                  ".tar.xz", ".tar.zst", ".zip"};

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// RFC 3986 scheme syntax on an already lower-cased string: ^[a-z][a-z0-9+.-]*$.
bool is_url_scheme(std::string_view text) {
  if (text.empty() || text[0] < 'a' || text[0] > 'z') {
    return false;
  }
  return std::all_of(text.begin(), text.end(), [](char c) {
    return (c >= 'a' && c <= 'z') || is_digit(c) || c == '+' || c == '.' || c == '-';
  });
}

// Step 7 of index.md's URL normalisation, on the text left after step 6: a host that is not a
// code forge (github.com, gitlab.com, bitbucket.org, codeberg.org, gitlab.*), and a last part
// that names an archive. A file site keeps many projects' archives under one folder.
bool is_archive_off_forge(std::string_view url) {
  const std::string_view host = url.substr(0, url.find('/'));
  if (host == "github.com" || host == "gitlab.com" || host == "bitbucket.org" ||
      host == "codeberg.org" || host.starts_with("gitlab.")) {
    return false;
  }
  const std::string_view file = url.substr(url.rfind('/') + 1);
  return host.size() < url.size() &&
         std::any_of(std::begin(archive_suffixes), std::end(archive_suffixes),
                     [&](std::string_view suffix) { return file.ends_with(suffix); });
}

// A path of an index taken apart: which library's folder, which version's, and what is below.
struct IndexPath {
  enum class Kind { none, library, source, patch, file };
  Kind kind = Kind::none;
  std::string_view library; // the folder, an address and nothing more
  std::string_view version;
  std::string_view below; // patch, file: the path in `patches/` or `files/`
};

IndexPath index_path(std::string_view path) {
  const auto part = [&] {
    const std::size_t end = path.find('/');
    const std::string_view name = path.substr(0, end);
    path = end == std::string_view::npos ? std::string_view() : path.substr(end + 1);
    return name;
  };
  IndexPath found;
  if (part() != "libraries") {
    return {};
  }
  found.library = part();
  if (path == library_file) {
    found.kind = IndexPath::Kind::library;
    return found;
  }
  if (part() != "versions") {
    return {};
  }
  found.version = part();
  if (path == source_file) {
    found.kind = IndexPath::Kind::source;
    return found;
  }
  const std::string_view folder = part();
  found.below = path;
  // Finder's file of a folder's looks, which a clone tried out with MUD_REGISTRY may hold.
  if (path.empty() || path == ".DS_Store" || path.ends_with("/.DS_Store")) {
    return {};
  }
  found.kind = folder == "patches" ? IndexPath::Kind::patch
               : folder == "files" ? IndexPath::Kind::file
                                   : IndexPath::Kind::none;
  return found;
}

std::vector<IndexFile> embedded_index_files() {
  std::vector<IndexFile> files;
  for (const std::string_view name : embedded_files(embedded_index)) {
    files.push_back({std::string(name.substr(embedded_index.size())),
                     std::string(embedded_file(name).value_or(""))});
  }
  return files;
}

// The files of the index this process uses: MUD_REGISTRY's folder, else the fetched copy,
// else the embedded ones.
struct UsedIndex {
  std::vector<IndexFile> files;
  std::string where; // before a path in errors
  bool fetched = false;
  std::string unreadable = {}; // why the fetched copy, which there is, is not the one used
};

// Whether a stranger's index may name what it does: one that came from a host names no folder or
// file of this machine as a source (index.md, "What an index may make mud do").
Result<void> check_fetched_sources(const Index& index) {
  for (const IndexEntry& entry : index.entries) {
    const auto check = [&](const std::string& what, const Pin& pin) -> Result<void> {
      if (names_host(pin.url)) {
        return {};
      }
      return fail(ticked(entry.name) + " " + entry.version + ": " + what + " must name a host: " +
                      ticked(pin.url),
                  "only an index on this machine may name a local source");
    };
    if (auto checked = check("its source", entry.source); !checked) {
      return checked;
    }
    for (const auto& [request, pin] : entry.settings.vendor) {
      if (auto checked = check("`vendor." + request + "`", pin); !checked) {
        return checked;
      }
    }
  }
  return {};
}

Result<UsedIndex> used_index() {
  if (const auto env = get_env(names::env_registry); env && !env->empty()) {
    auto files =
        read_index_dir(*env, "the index folder " + std::string(names::env_registry) + " names");
    if (!files) {
      return std::unexpected(files.error());
    }
    return UsedIndex{std::move(*files), *env + "/", false};
  }
  auto source = index_source();
  if (!source) {
    return std::unexpected(source.error());
  }
  if (*source) {
    if (const auto dir = fetched_index_dir(**source)) {
      auto files = read_index_dir(*dir, "the fetched index");
      if (files) {
        return UsedIndex{std::move(*files), dir->generic_string() + "/", true};
      }
      return UsedIndex{embedded_index_files(), std::string(embedded_index), false,
                       files.error().message};
    }
  }
  return UsedIndex{embedded_index_files(), std::string(embedded_index), false};
}

std::string without_carriage_returns(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) {
      out += text[i];
    }
  }
  return out;
}

} // namespace

bool index_reads(std::string_view path) {
  return path == installs_file || path == results_file || path == format_file ||
         index_path(path).kind != IndexPath::Kind::none;
}

bool index_leads_through(std::string_view path) {
  std::vector<std::string_view> parts;
  for (std::string_view rest = path;;) {
    const std::size_t end = rest.find('/');
    parts.push_back(rest.substr(0, end));
    if (end == std::string_view::npos) {
      break;
    }
    rest.remove_prefix(end + 1);
  }
  if (parts[0] != "libraries") {
    return path == installs_file || path == results_file || path == format_file ||
           installs_file.starts_with(std::string(path) + "/");
  }
  if (parts.size() < 3) {
    return true;
  }
  if (parts[2] != "versions") {
    return parts.size() == 3 && parts[2] == library_file;
  }
  return parts.size() < 5 || parts[4] == "patches" || parts[4] == "files" ||
         (parts.size() == 5 && parts[4] == source_file);
}

std::vector<std::string> index_read_patterns() {
  const std::string version = "/libraries/*/versions/*/";
  return {"/libraries/*/" + std::string(library_file), version + std::string(source_file),
          version + "patches/", version + "files/", "/" + std::string(installs_file),
          "/" + std::string(results_file), "/" + std::string(format_file)};
}

Result<std::vector<IndexFile>> read_index_dir(const std::filesystem::path& dir,
                                              const std::string& what) {
  namespace fs = std::filesystem;
  std::error_code ec;
  if (!fs::is_directory(dir, ec) || ec) {
    return fail(what + " is not a folder: " + dir.string());
  }
  std::vector<IndexFile> files;
  std::uintmax_t total = 0;
  // A link would have mud read, and put into a source, what is somewhere else on this machine.
  const auto no_link = [&](const std::string& path) -> Result<fs::file_status> {
    std::error_code error;
    const fs::file_status status = fs::symlink_status(dir / path, error);
    bool link = fs::is_symlink(status);
#ifdef _MSC_VER
    link = link || status.type() == fs::file_type::junction;
#endif
    if (link) {
      return fail(what + " holds a symbolic link: " + (dir / path).string());
    }
    return status;
  };
  const auto cannot = [&](const fs::path& path, const std::error_code& why) {
    return fail("cannot read " + what + " " + path.string() + ": " + os_message(why));
  };
  // Folder by folder, so that nothing is read of the notes, the examples and what else a clone
  // of the index holds.
  const auto names_in = [&](const std::string& path) -> Result<std::vector<std::string>> {
    if (auto checked = no_link(path); !checked) {
      return std::unexpected(checked.error());
    }
    const fs::path folder = dir / path;
    std::vector<std::string> names;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
      names.push_back(it->path().filename().string());
    }
    if (error && error != std::errc::no_such_file_or_directory &&
        error != std::errc::not_a_directory) {
      return cannot(folder, error);
    }
    std::sort(names.begin(), names.end());
    return names;
  };
  const auto take = [&](const std::string& path) -> Result<bool> {
    auto status = no_link(path);
    if (!status) {
      return std::unexpected(status.error());
    }
    if (!fs::is_regular_file(*status)) {
      return false;
    }
    std::error_code error;
    const std::uintmax_t size = fs::file_size(dir / path, error);
    if (error) {
      return cannot(dir / path, error);
    }
    if (size > largest_index - total) {
      return fail(what + " is larger than " + std::to_string(largest_index / (1024 * 1024)) +
                  " MB with " + (dir / path).string());
    }
    total += size;
    auto text = read_file(dir / path);
    if (!text) {
      return std::unexpected(text.error());
    }
    files.push_back({path, std::move(*text)});
    return true;
  };
  // Every file below `path`, at any depth.
  const auto take_tree = [&](const auto& self, const std::string& path) -> Result<void> {
    auto names = names_in(path);
    if (!names) {
      return std::unexpected(names.error());
    }
    for (const std::string& name : *names) {
      const std::string child = path + "/" + name;
      auto taken = take(child);
      if (!taken) {
        return std::unexpected(taken.error());
      }
      if (!*taken) {
        if (auto below = self(self, child); !below) {
          return below;
        }
      }
    }
    return {};
  };
  auto libraries = names_in("libraries");
  if (!libraries) {
    return std::unexpected(libraries.error());
  }
  for (const std::string& library : *libraries) {
    const std::string folder = "libraries/" + library + "/";
    if (auto checked = no_link("libraries/" + library); !checked) {
      return std::unexpected(checked.error());
    }
    auto taken = take(folder + std::string(library_file));
    if (!taken) {
      return std::unexpected(taken.error());
    }
    if (!*taken) {
      continue;
    }
    auto versions = names_in(folder + "versions");
    if (!versions) {
      return std::unexpected(versions.error());
    }
    for (const std::string& version : *versions) {
      const std::string below = folder + "versions/" + version + "/";
      if (auto checked = no_link(folder + "versions/" + version); !checked) {
        return std::unexpected(checked.error());
      }
      auto source = take(below + std::string(source_file));
      if (!source) {
        return std::unexpected(source.error());
      }
      if (!*source) {
        continue;
      }
      for (const char* changes : {"patches", "files"}) {
        if (auto tree = take_tree(take_tree, below + changes); !tree) {
          return std::unexpected(tree.error());
        }
      }
    }
  }
  if (auto measured = no_link(std::string(installs_file.substr(0, installs_file.find('/'))));
      !measured) {
    return std::unexpected(measured.error());
  }
  for (const std::string_view file : {installs_file, results_file, format_file}) {
    if (auto taken = take(std::string(file)); !taken) {
      return std::unexpected(taken.error());
    }
  }
  return files;
}

Result<int> parse_index_format(std::string_view text) {
  while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) {
    text.remove_suffix(1);
  }
  int number = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
  if (error != std::errc() || end != text.data() + text.size() || number < 1) {
    return fail(std::string(format_file) + " must hold one whole number, the format of the index");
  }
  return number;
}

Result<Index> read_index(const std::vector<IndexFile>& files, std::string_view where,
                         std::string_view system, UnknownKeys unknown) {
  if (const auto file = std::ranges::find(files, format_file, &IndexFile::name);
      file != files.end()) {
    const auto number = parse_index_format(file->text);
    if (!number) {
      return fail(std::string(where) + number.error().message);
    }
    if (*number > index_format) {
      return fail(std::string(where) + std::string(format_file) + ": the index has format " +
                      std::to_string(*number) + ", and this " + std::string(names::tool) +
                      " reads up to " + std::to_string(index_format),
                  "to update " + std::string(names::tool) + ": " + how_to_update());
    }
  }
  // By folder: they say which files belong together, and nothing else.
  struct Folder {
    std::optional<IndexFile> library;
    std::map<std::string_view, LibraryFiles::Version> versions;
  };
  std::map<std::string_view, Folder> folders;
  for (const IndexFile& file : files) {
    const IndexPath path = index_path(file.name);
    if (path.kind == IndexPath::Kind::none) {
      continue;
    }
    const std::string shown = std::string(where) + file.name;
    Folder& folder = folders[path.library];
    if (path.kind == IndexPath::Kind::library) {
      folder.library = IndexFile{shown, file.text};
      continue;
    }
    LibraryFiles::Version& version = folder.versions[path.version];
    if (path.kind == IndexPath::Kind::source) {
      version.source = IndexFile{shown, file.text};
      continue;
    }
    const bool patch = path.kind == IndexPath::Kind::patch;
    if (patch && (!path.below.ends_with(".patch") ||
                  path.below.find('/') != std::string_view::npos)) {
      return fail(shown + ": `patches/` holds files that end in `.patch`, and nothing else");
    }
    (patch ? version.changes.patches : version.changes.files)
        .push_back({std::string(path.below), sha256_hex(file.text), file.text});
  }
  std::vector<IndexEntry> entries;
  for (auto& [name, folder] : folders) {
    if (!folder.library) {
      continue;
    }
    LibraryFiles library{std::move(*folder.library), {}};
    for (auto& [version, own] : folder.versions) {
      if (own.source.name.empty()) {
        continue;
      }
      for (std::vector<SourceChange>* changes : {&own.changes.patches, &own.changes.files}) {
        std::sort(changes->begin(), changes->end(),
                  [](const SourceChange& a, const SourceChange& b) { return a.path < b.path; });
      }
      library.versions.push_back(std::move(own));
    }
    auto versions = read_library(library, system, unknown);
    if (!versions) {
      return std::unexpected(versions.error());
    }
    // Two folders of one name would be one library to everything else.
    if (std::ranges::any_of(entries, [&](const IndexEntry& entry) {
          return entry.name == versions->front().name;
        })) {
      return fail(library.library.name + ": another library is named " +
                  ticked(versions->front().name) + " too");
    }
    std::ranges::move(*versions, std::back_inserter(entries));
  }
  return make_index(std::move(entries));
}

std::optional<PackageGuess> guess_package(const Index& index, std::string_view name) {
  const std::string wanted = ascii_lower(name);
  if (const IndexEntry* entry = index.find(wanted); entry != nullptr && name != wanted) {
    return PackageGuess{entry->name, true};
  }
  for (const IndexEntry& entry : index.entries) {
    for (const std::string& find : entry.settings.find) {
      if (ascii_lower(find) == wanted) {
        return PackageGuess{entry.name, true};
      }
    }
  }
  const IndexEntry* closest = nullptr;
  std::size_t best = 3;
  for (const IndexEntry& entry : index.entries) {
    if (const std::size_t found = edit_distance(name, entry.name); found < best) {
      best = found;
      closest = &entry;
    }
  }
  if (closest == nullptr) {
    return std::nullopt;
  }
  return PackageGuess{closest->name, false};
}

std::vector<const IndexEntry*> Index::versions(std::string_view name) const {
  std::vector<const IndexEntry*> found;
  for (auto it = std::lower_bound(entries.begin(), entries.end(), name,
                                  [](const IndexEntry& entry, std::string_view target) {
                                    return entry.name < target;
                                  });
       it != entries.end() && it->name == name; ++it) {
    found.push_back(&*it);
  }
  return found;
}

const IndexEntry* Index::newest(std::string_view name, std::string_view beside) const {
  const std::vector<const IndexEntry*> all = versions(name);
  for (auto it = all.rbegin(); it != all.rend(); ++it) {
    if ((*it)->withdrawn.empty() && !is_prerelease((*it)->version) &&
        (beside.empty() || compatible_versions((*it)->version, beside, (*it)->breaks_at))) {
      return *it;
    }
  }
  return nullptr;
}

const IndexEntry* Index::find(std::string_view name) const {
  if (const IndexEntry* usable = newest(name)) {
    return usable;
  }
  const std::vector<const IndexEntry*> all = versions(name);
  return all.empty() ? nullptr : all.back();
}

const IndexEntry* Index::find(std::string_view name, std::string_view version) const {
  for (const IndexEntry* entry : versions(name)) {
    if (compare_versions(entry->version, version) == 0) {
      return entry;
    }
  }
  return nullptr;
}

std::vector<const IndexEntry*> Index::libraries() const {
  std::vector<const IndexEntry*> found;
  for (const IndexEntry& entry : entries) {
    if (found.empty() || found.back()->name != entry.name) {
      found.push_back(find(entry.name));
    }
  }
  return found;
}

Result<Index> make_index(std::vector<IndexEntry> entries) {
  std::sort(entries.begin(), entries.end(), [](const IndexEntry& a, const IndexEntry& b) {
    return a.name != b.name ? a.name < b.name : compare_versions(a.version, b.version) < 0;
  });

  for (std::size_t i = 1; i < entries.size(); ++i) {
    if (entries[i - 1].name == entries[i].name &&
        compare_versions(entries[i - 1].version, entries[i].version) == 0) {
      return fail("the index has version " + entries[i].version + " of " +
                  ticked(entries[i].name) + " twice");
    }
  }

  std::map<std::string, std::string> owner_by_find;
  std::map<std::string, std::vector<UrlClaim>> owners_by_url;

  for (const IndexEntry& entry : entries) {
    const auto claim_find = [&](std::string_view cmake_name) -> Result<void> {
      if (cmake_name.empty()) {
        return {};
      }
      const std::string key = ascii_lower(cmake_name);
      const auto [it, inserted] = owner_by_find.emplace(key, entry.name);
      if (!inserted && it->second != entry.name) {
        return fail("index entries " + ticked(it->second) + " and " + ticked(entry.name) +
                    " both claim CMake package name " + ticked(cmake_name));
      }
      return {};
    };

    if (auto ok = claim_find(entry.name); !ok) {
      return std::unexpected(ok.error());
    }
    for (const std::string& find_name : entry.settings.find) {
      if (auto ok = claim_find(find_name); !ok) {
        return std::unexpected(ok.error());
      }
    }

    const auto claim_url = [&](std::string_view url) -> Result<void> {
      if (url.empty()) {
        return {};
      }
      const std::string key = normalize_url(url);
      std::vector<UrlClaim>& owners = owners_by_url[key];
      const UrlClaim claim{entry.name, entry_ref_prefix(entry.source)};
      for (const UrlClaim& owner : owners) {
        if (owner.package == entry.name) {
          continue; // another version of it
        }
        // Told apart only by what their refs start with (index.md, "Shared repositories").
        if (owner.ref_prefix.empty() || claim.ref_prefix.empty() ||
            owner.ref_prefix == claim.ref_prefix) {
          return fail("index entries " + ticked(owner.package) + " and " + ticked(entry.name) +
                          " both claim URL " + ticked(key),
                      "entries may share a repository only when their tags or branches start "
                      "differently before the first digit, as `c-7.0.2` and `cpp-9.0.0` do");
        }
      }
      if (std::ranges::find(owners, claim) == owners.end()) {
        owners.push_back(claim);
      }
      return {};
    };

    if (auto ok = claim_url(entry.source.url); !ok) {
      return std::unexpected(ok.error());
    }
    for (const std::string& repo : entry.repositories) {
      if (auto ok = claim_url(repo); !ok) {
        return std::unexpected(ok.error());
      }
    }
  }

  return Index{std::move(entries)};
}

Result<IndexEntry> read_index_entry(std::string_view toml_text, std::string_view file_name) {
  auto entry = parse_index_entry(toml_text, file_name);
  if (entry) {
    entry->text = without_carriage_returns(toml_text);
  }
  return entry;
}

Result<Index> with_locked_entries(const Index& index, std::vector<IndexEntry> locked) {
  std::set<std::string> names;
  std::set<std::string> finds;
  std::vector<std::pair<std::string, std::string>> urls; // normalised URL, ref prefix
  for (const IndexEntry& entry : locked) {
    names.insert(entry.name);
    finds.insert(ascii_lower(entry.name));
    for (const std::string& find_name : entry.settings.find) {
      finds.insert(ascii_lower(find_name));
    }
    urls.emplace_back(normalize_url(entry.source.url), entry_ref_prefix(entry.source));
    for (const std::string& repo : entry.repositories) {
      urls.emplace_back(normalize_url(repo), entry_ref_prefix(entry.source));
    }
  }
  // Whether an index entry claims what a recorded one claims, as make_index would refuse.
  const auto clashes = [&](const IndexEntry& entry) {
    if (finds.contains(ascii_lower(entry.name)) ||
        std::ranges::any_of(entry.settings.find, [&](const std::string& find_name) {
          return finds.contains(ascii_lower(find_name));
        })) {
      return true;
    }
    const std::string prefix = entry_ref_prefix(entry.source);
    const auto clashes_url = [&](std::string_view url) {
      const std::string key = normalize_url(url);
      return std::ranges::any_of(urls, [&](const auto& claim) {
        return claim.first == key &&
               (claim.second.empty() || prefix.empty() || claim.second == prefix);
      });
    };
    return clashes_url(entry.source.url) || std::ranges::any_of(entry.repositories, clashes_url);
  };
  std::vector<IndexEntry> entries = std::move(locked);
  for (const IndexEntry& entry : index.entries) {
    if (!names.contains(entry.name) && !clashes(entry)) {
      entries.push_back(entry);
    }
  }
  return make_index(std::move(entries));
}

Result<Index> read_fetched_index(const std::vector<IndexFile>& files, std::string_view where) {
  auto index = read_index(files, where, target_system(), UnknownKeys::ignored);
  const auto source = index_source();
  if (index && source && *source && names_host((*source)->url)) {
    if (auto checked = check_fetched_sources(*index); !checked) {
      return std::unexpected(checked.error());
    }
  }
  return index;
}

Result<Index> load_index() {
  internal::count_index_read();
  auto used = used_index();
  if (!used) {
    return std::unexpected(used.error());
  }
  auto index = used->fetched ? read_fetched_index(used->files, used->where)
                             : read_index(used->files, used->where);
  // A fetched copy that this mud cannot read, such as one written for a newer mud: the
  // built-in index answers.
  const std::string why = !used->unreadable.empty() ? used->unreadable
                          : !index && used->fetched ? index.error().message
                                                    : std::string();
  if (!why.empty()) {
    warning("the fetched index does not load, so the built-in one is used: " + why);
  }
  if (!index && used->fetched) {
    return read_index(embedded_index_files(), embedded_index);
  }
  if (index) {
    index->fetched = used->fetched;
  }
  return index;
}

std::vector<Installs> parse_installs(std::string_view text) {
  std::vector<Installs> rows;
  while (!text.empty()) {
    const std::size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view() : text.substr(end + 1);
    std::vector<std::string_view> words;
    for (std::size_t at = 0; at < line.size();) {
      const std::size_t start = line.find_first_not_of(" \t\r", at);
      if (start == std::string_view::npos) break;
      const std::size_t stop = std::min(line.find_first_of(" \t\r", start), line.size());
      words.push_back(line.substr(start, stop - start));
      at = stop;
    }
    if (words.size() < 2 || words.front().starts_with('#')) continue;
    Installs row{std::string(words[0]), std::string(words[1]), {}, {}};
    bool good = true;
    for (std::size_t i = 2; i < words.size(); ++i) {
      const std::size_t equals = words[i].find('=');
      const std::string_view key = words[i].substr(0, equals);
      std::vector<std::string>* into = key == "pc"        ? &row.modules
                                       : key == "include" ? &row.includes
                                                          : nullptr;
      if (into == nullptr || equals == std::string_view::npos) {
        good = false;
        break;
      }
      std::string_view list = words[i].substr(equals + 1);
      while (!list.empty()) {
        const std::size_t comma = list.find(',');
        if (comma != 0) into->emplace_back(list.substr(0, comma));
        list = comma == std::string_view::npos ? std::string_view() : list.substr(comma + 1);
      }
    }
    if (good) rows.push_back(std::move(row));
  }
  return rows;
}

namespace {

// A file that the index's builds write, of the index in use: MUD_REGISTRY's folder, else the fetched
// copy, else the built-in one. Empty when there is none.
std::string measured_file(std::string_view file) {
  if (const auto env = get_env(names::env_registry); env && !env->empty()) {
    return read_file(std::filesystem::path(*env) / file).value_or("");
  }
  if (const auto source = index_source(); source && *source) {
    if (const auto dir = fetched_index_dir(**source)) {
      if (auto text = read_file(*dir / file)) return std::move(*text);
    }
  }
  return std::string(embedded_file(std::string(embedded_index) + std::string(file)).value_or(""));
}

} // namespace

std::vector<Installs> load_installs() { return parse_installs(measured_file(installs_file)); }

MeasuredNeeds parse_measured_needs(std::string_view json_text) {
  using nlohmann::json;
  MeasuredNeeds needs;
  const json all = json::parse(json_text, nullptr, false);
  const auto member = [](const json& object, const char* key) -> const json& {
    static const json none = json::object();
    const auto found = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && found != object.end() ? *found : none;
  };
  for (const auto& [name, versions] : member(all, "libraries").items()) {
    if (!versions.is_object()) continue;
    for (const auto& [version, systems] : versions.items()) {
      if (!systems.is_object()) continue;
      for (const auto& [system, one] : systems.items()) {
        if (member(one, "result") != "pass") continue;
        std::set<std::string>& all_needs = needs[{name, version}];
        for (const char* key : {"deps", "tools"}) {
          for (const json& need : member(one, key)) {
            if (need.is_string()) all_needs.insert(need.get<std::string>());
          }
        }
      }
    }
  }
  return needs;
}

MeasuredNeeds load_measured_needs() { return parse_measured_needs(measured_file(results_file)); }

namespace {

std::vector<std::string> packages_holding(const std::vector<Installs>& rows,
                                          std::vector<std::string> Installs::*list,
                                          std::string_view name) {
  std::vector<std::string> out;
  const std::string wanted = ascii_lower(name);
  for (const Installs& row : rows) {
    if (!wanted.empty() &&
        std::ranges::find(out, row.package) == out.end() &&
        std::ranges::any_of(row.*list, [&](const std::string& n) { return ascii_lower(n) == wanted; })) {
      out.push_back(row.package);
    }
  }
  return out;
}

} // namespace

std::vector<std::string> packages_installing_module(const std::vector<Installs>& rows,
                                                    std::string_view module) {
  return packages_holding(rows, &Installs::modules, module);
}

std::vector<std::string> packages_installing_header(const std::vector<Installs>& rows,
                                                    std::string_view header) {
  std::string first(header.substr(0, header.find_first_of("/\\")));
  return packages_holding(rows, &Installs::includes, first);
}

Result<std::string> load_index_digest() {
  // A fetched copy is never changed: its commit says what is in it.
  if (const auto source = index_source(); source && *source) {
    if (const auto dir = fetched_index_dir(**source)) {
      return sha256_hex("fetched " + dir->filename().string());
    }
  }
  auto used = used_index();
  if (!used) {
    return std::unexpected(used.error());
  }
  std::string input;
  for (const IndexFile& file : used->files) {
    if (file.name == installs_file || file.name == results_file) {
      continue; // measured: it changes no build
    }
    for (const std::string_view field : {std::string_view(file.name), std::string_view(file.text)}) {
      input += std::to_string(field.size()) + ':';
      input += field;
    }
  }
  return sha256_hex(input);
}

std::string ref_prefix(std::string_view ref) {
  const bool commit = ref.size() >= 7 && ref.size() <= 40 &&
                      std::all_of(ref.begin(), ref.end(), [](char c) {
                        return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
                      });
  if (commit) {
    return {};
  }
  return std::string(ref.begin(), std::find_if(ref.begin(), ref.end(), is_digit));
}

std::string normalize_url(std::string_view url) {
  // 1. Lower-case everything. An absolute path is its `file:` URL.
  std::string out = ascii_lower(url);
  if (out.starts_with('/')) {
    out.insert(0, "file://");
  } else if (out.size() > 2 && out[0] >= 'a' && out[0] <= 'z' && out[1] == ':' &&
             (out[2] == '/' || out[2] == '\\')) {
    out.insert(0, "file:///");
  }

  // 2. A `file:` URL: remove `file://`, a trailing `/` and a trailing `.git`;
  //    the key is `file:` followed by the whole path. Stop.
  if (out.starts_with("file:")) {
    std::string_view path = out;
    if (path.starts_with("file://")) {
      path.remove_prefix(7);
    } else {
      path.remove_prefix(5);
    }
    while (path.size() > 1 && path.back() == '/') {
      path.remove_suffix(1);
    }
    if (path.ends_with(".git")) {
      path.remove_suffix(4);
    }
    return "file:" + std::string(path);
  }

  // 3. Remove the scheme (`https://`, `git://`, `ssh://`, `git+https://`, ...).
  if (const std::size_t scheme_end = out.find("://");
      scheme_end != std::string::npos &&
      is_url_scheme(std::string_view(out).substr(0, scheme_end))) {
    out.erase(0, scheme_end + 3);
  }

  // 4. Remove user information: everything up to an `@` that comes before the first `/`.
  {
    const std::size_t slash = out.find('/');
    const std::string_view authority =
        slash == std::string::npos ? std::string_view(out) : std::string_view(out).substr(0, slash);
    if (const std::size_t at = authority.rfind('@'); at != std::string_view::npos) {
      out.erase(0, at + 1);
    }
  }

  // 5. Remove a port: `:` followed by digits, before the first `/`.
  {
    const std::size_t slash = out.find('/');
    const std::string_view authority =
        slash == std::string::npos ? std::string_view(out) : std::string_view(out).substr(0, slash);
    if (const std::size_t colon = authority.rfind(':'); colon != std::string_view::npos) {
      const std::string_view port = authority.substr(colon + 1);
      if (!port.empty() && std::all_of(port.begin(), port.end(), is_digit)) {
        out.erase(colon, 1 + port.size());
      }
    }
  }

  // 6. Turn `host:path` into `host/path`: a `:` before the first `/` becomes `/`.
  {
    const std::size_t slash = out.find('/');
    const std::size_t colon = out.find(':');
    if (colon != std::string::npos && (slash == std::string::npos || colon < slash)) {
      out[colon] = '/';
    }
  }

  // 7. An archive on a host that is not a code forge: the key is the whole path. Stop.
  if (is_archive_off_forge(out)) {
    return out;
  }

  // 8. Keep the first three parts separated by `/`: host, owner, repository. Drop the rest.
  {
    std::size_t slashes = 0;
    for (std::size_t i = 0; i < out.size(); ++i) {
      if (out[i] == '/') {
        ++slashes;
        if (slashes == 3) {
          out.resize(i);
          break;
        }
      }
    }
  }

  // 9. Remove a trailing `.git`.
  if (out.ends_with(".git")) {
    out.resize(out.size() - 4);
  }

  return out;
}

std::optional<std::string>
NameMap::package_for_find(std::string_view cmake_name,
                          const std::vector<std::string>& names) const {
  if (const auto it = by_find.find(ascii_lower(cmake_name)); it != by_find.end()) {
    return it->second;
  }
  for (const std::string& name : names) {
    if (const auto it = by_find.find(ascii_lower(name)); it != by_find.end()) {
      return it->second;
    }
  }
  return std::nullopt;
}

std::optional<std::string> NameMap::package_for_url(std::string_view url, std::string_view ref,
                                                    std::string_view name) const {
  const auto it = by_url.find(normalize_url(url));
  if (it == by_url.end() || it->second.empty()) {
    return std::nullopt;
  }
  const std::vector<UrlClaim>& claims = it->second;
  if (claims.size() == 1) {
    return claims.front().package;
  }
  if (const std::string prefix = ref_prefix(ref); !prefix.empty()) {
    for (const UrlClaim& claim : claims) {
      if (claim.ref_prefix == prefix) {
        return claim.package;
      }
    }
    return std::nullopt;
  }
  if (const auto named = package_for_find(name)) {
    for (const UrlClaim& claim : claims) {
      if (claim.package == *named) {
        return claim.package;
      }
    }
  }
  return std::nullopt;
}

Result<NameMap> make_name_map(const Index& index, const std::vector<NameSource>& roots) {
  NameMap map;

  for (const IndexEntry& entry : index.entries) {
    if (!entry.name.empty()) {
      map.by_find.insert_or_assign(ascii_lower(entry.name), entry.name);
    }
    for (const std::string& find_name : entry.settings.find) {
      if (!find_name.empty()) {
        map.by_find.insert_or_assign(ascii_lower(find_name), entry.name);
      }
    }
    const auto add_index_url = [&](std::string_view url) {
      if (url.empty()) {
        return;
      }
      std::vector<UrlClaim>& claims = map.by_url[normalize_url(url)];
      const auto own = std::ranges::find(claims, entry.name, &UrlClaim::package);
      if (own == claims.end()) {
        claims.push_back({entry.name, entry_ref_prefix(entry.source)});
      } else {
        own->ref_prefix = entry_ref_prefix(entry.source); // the newest version's
      }
    };
    if (entry.withdrawn.empty()) {
      map.versions[entry.name].push_back(entry.version);
    }
    add_index_url(entry.source.url);
    for (const std::string& repo : entry.repositories) {
      add_index_url(repo);
    }
    if (!entry.systems.empty() &&
        std::ranges::find(entry.systems, target_system()) == entry.systems.end()) {
      map.elsewhere[entry.name] = entry.systems;
    }
  }

  std::set<std::string> index_keys;
  for (const auto& [key, claims] : map.by_url) {
    index_keys.insert(key);
  }

  // Track which root index claimed each lower-cased CMake package name so that a dependency
  // naming itself in `find` (such as `zlib` with `find = ["ZLIB"]`) never conflicts with itself,
  // while two distinct root dependencies always do.
  std::map<std::string, std::size_t> root_find_owner;

  for (std::size_t i = 0; i < roots.size(); ++i) {
    const NameSource& root = roots[i];
    if (!root.version.empty()) {
      map.in_use[root.name] = root.version;
    }

    const auto claim_root_find = [&](std::string_view cmake_name) -> Result<void> {
      if (cmake_name.empty()) {
        return {};
      }
      const std::string key = ascii_lower(cmake_name);
      const auto [it, inserted] = root_find_owner.emplace(key, i);
      if (!inserted && it->second != i) {
        return fail("dependencies " + ticked(roots[it->second].name) + " and " +
                        ticked(root.name) + " both claim CMake package name " + ticked(cmake_name),
                    {}, exit_usage);
      }
      map.by_find.insert_or_assign(key, root.name);
      return {};
    };

    if (auto ok = claim_root_find(root.name); !ok) {
      return std::unexpected(ok.error());
    }
    for (const std::string& find_name : root.find) {
      if (auto ok = claim_root_find(find_name); !ok) {
        return std::unexpected(ok.error());
      }
    }

    for (const std::string& url : root.urls) {
      if (url.empty()) {
        continue;
      }
      const std::string key = normalize_url(url);
      // The index's claims, or an earlier root dependency's, which this one replaces.
      std::vector<UrlClaim>& claims = map.by_url[key];
      const bool indexed = index_keys.contains(key);
      if (indexed && std::ranges::none_of(claims, [&](const UrlClaim& claim) {
            return claim.package == root.name;
          })) {
        std::string owners;
        for (std::size_t c = 0; c < claims.size(); ++c) {
          owners += (c == 0 ? "" : c + 1 == claims.size() ? " or " : ", ") +
                    ticked(claims[c].package);
        }
        return fail("dependency " + ticked(root.name) + " uses a URL that belongs to index "
                    "package " +
                        owners,
                    "declare it under the name " + owners + " instead of " + ticked(root.name),
                    exit_usage);
      }
      if (!indexed) {
        claims = {{root.name, ""}};
      }
    }
  }

  return map;
}

} // namespace mud
