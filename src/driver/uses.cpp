// Where the libraries of a configured build really come from. Rules: docs/contracts/wrapped.md,
// "Where a package comes from".
#include "driver/uses.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <system_error>
#include <utility>

#include "driver/driver.hpp"
#include "intercept/intercept.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/project_dir.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

fs::path real_path(const fs::path& path) {
  std::error_code error;
  fs::path result = fs::weakly_canonical(path, error);
  return (error ? path : result).lexically_normal();
}

bool under(const fs::path& root, const fs::path& path) {
  const std::string text = path.lexically_relative(root).generic_string();
  return !text.empty() && !text.starts_with("..");
}

} // namespace

std::vector<std::string> candidates(std::string_view name) {
  std::string base(name.substr(name.find_last_of('/') == std::string_view::npos
                                   ? 0
                                   : name.find_last_of('/') + 1));
  for (const std::string_view extension : {".hpp", ".hxx", ".hh", ".h", ".pc"}) {
    if (base.ends_with(extension)) base.resize(base.size() - extension.size());
  }
  std::vector<std::string> out;
  const auto add = [&](std::string candidate) {
    candidate = lowered(candidate);
    if (!candidate.empty() && std::ranges::find(out, candidate) == out.end()) {
      out.push_back(std::move(candidate));
    }
  };
  add(base);
  std::string stem = base;
  if (const std::size_t dash = stem.find_last_of('-');
      dash != std::string::npos && dash + 1 < stem.size() &&
      std::isdigit(static_cast<unsigned char>(stem[dash + 1]))) {
    stem.resize(dash);
    add(stem);
  }
  while (stem.ends_with('+')) stem.pop_back();
  add(stem);
  if (lowered(stem).starts_with("lib") && stem.size() > 3) {
    add(stem.substr(3));
  } else {
    add("lib" + stem);
  }
  return out;
}

std::string variable_base(std::string_view variable) {
  const std::string name = lowered(variable);
  for (const std::string_view suffix :
       {"_library_release", "_library_debug", "_libraries", "_library", "_libs", "_lib",
        "_include_directories", "_include_directory", "_include_dirs", "_include_dir",
        "_include_path", "_includes", "_include", "_incdir", "_inc", "_headers", "_header",
        "_root_dir", "_root", "_dir", "_path"}) {
    if (name.ends_with(suffix) && name.size() > suffix.size()) {
      return name.substr(0, name.size() - suffix.size());
    }
  }
  return name;
}

namespace {

// The one index package of `packages`, else nothing.
std::optional<std::string> only(const Index& index, const std::vector<std::string>& packages) {
  if (packages.size() != 1 || !index.find(packages.front())) return std::nullopt;
  return packages.front();
}

} // namespace

PackageNamer::PackageNamer() {
  if (auto loaded = load_index()) {
    index = std::move(*loaded);
    if (auto made = make_name_map(*index, {})) map = std::move(*made);
    installs = load_installs();
  }
}

std::optional<std::string> PackageNamer::package_for(std::string_view name,
                                                     MissingLookup::Kind kind) const {
  if (!index || !map) return std::nullopt;
  if (kind == MissingLookup::Kind::pkg_config) {
    if (auto package = only(*index, packages_installing_module(installs, name))) return package;
  } else if (kind == MissingLookup::Kind::include_file || kind == MissingLookup::Kind::path ||
             kind == MissingLookup::Kind::file) {
    // A folder with a package's name is that package's, whoever else puts a file into one:
    // trompeloeil installs boost/trompeloeil.hpp, and basis_universal a zstd folder.
    if (const std::size_t slash = name.find_first_of("/\\"); slash != std::string_view::npos) {
      const std::string folder = lowered(name.substr(0, slash));
      if (index->find(folder)) return folder;
      if (auto package = map->package_for_find(folder)) return package;
    }
    if (auto package = only(*index, packages_installing_header(installs, name))) return package;
  }
  std::vector<std::string> names = candidates(name);
  if (const std::size_t slash = name.find_first_of("/\\");
      slash != std::string_view::npos && kind != MissingLookup::Kind::pkg_config) {
    for (std::string& candidate : candidates(name.substr(0, slash))) {
      names.push_back(std::move(candidate));
    }
  }
  for (const std::string& candidate : names) {
    if (index->find(candidate)) return candidate;
    if (auto package = map->package_for_find(candidate)) return package;
  }
  return std::nullopt;
}

std::optional<std::string> library_stem(const fs::path& file) {
  std::string name = file.filename().string();
  if (const std::size_t so = name.find(".so"); so != std::string::npos && so > 0 &&
                                               (so + 3 == name.size() || name[so + 3] == '.')) {
    name.resize(so);
  } else {
    bool library = false;
    for (const std::string_view extension : {".a", ".lib", ".dylib", ".tbd"}) {
      if (name.ends_with(extension) && name.size() > extension.size()) {
        name.resize(name.size() - extension.size());
        library = true;
        break;
      }
    }
    if (!library) return std::nullopt;
    // libz.1.dylib, libz.dll.a
    if (name.ends_with(".dll")) name.resize(name.size() - 4);
    for (std::size_t dot = name.rfind('.');
         dot != std::string::npos && dot + 1 < name.size() &&
         std::ranges::all_of(name.substr(dot + 1),
                             [](unsigned char c) { return std::isdigit(c) != 0; });
         dot = name.rfind('.')) {
      name.resize(dot);
    }
  }
  if (name.starts_with("lib") && name.size() > 3) name.erase(0, 3);
  return lowered(name);
}

// --- build.ninja -------------------------------------------------------------------------------

void each_statement(std::string_view ninja, const std::function<void(const BuildStatement&)>& use) {
  BuildStatement statement;
  const auto finish = [&] {
    if (!statement.includes.empty() || !statement.defines.empty() ||
        !statement.link_libraries.empty()) {
      use(statement);
    }
    statement = {};
  };
  while (!ninja.empty()) {
    const std::size_t end = ninja.find('\n');
    std::string_view line = ninja.substr(0, end);
    ninja.remove_prefix(end == std::string_view::npos ? ninja.size() : end + 1);
    if (line.ends_with('\r')) line.remove_suffix(1);
    if (line.starts_with("build ")) {
      finish();
      line.remove_prefix(6);
      // "build a.o: RULE inputs": a ':' of the path itself is written "$:".
      std::size_t colon = line.find(':');
      while (colon != std::string_view::npos && colon > 0 && line[colon - 1] == '$') {
        colon = line.find(':', colon + 1);
      }
      statement.output = line.substr(0, colon);
      continue;
    }
    if (!line.starts_with("  ")) continue;
    const std::size_t equals = line.find(" = ");
    if (equals == std::string_view::npos) continue;
    const std::string_view key = line.substr(2, equals - 2);
    const std::string_view value = line.substr(equals + 3);
    if (key == "DEFINES") {
      statement.defines = value;
    } else if (key == "INCLUDES") {
      statement.includes = value;
    } else if (key == "LINK_FLAGS") {
      statement.link_flags = value;
    } else if (key == "LINK_PATH") {
      statement.link_path = value;
    } else if (key == "LINK_LIBRARIES") {
      statement.link_libraries = value;
    }
  }
  finish();
}

std::vector<std::string> build_words(std::string_view value) {
  std::vector<std::string> words;
  std::string word;
  bool any = false;
  char quote = 0;
  for (std::size_t i = 0; i < value.size(); ++i) {
    char c = value[i];
    if (c == '$' && i + 1 < value.size()) {
      c = value[++i]; // Ninja's: "$ ", "$:" and "$$"
      if (c != ' ' || quote != 0) {
        word += c;
        any = true;
        continue;
      }
    }
    if (quote != 0) {
      if (c == quote) {
        quote = 0;
        continue;
      }
    } else if (c == '"' || c == '\'') {
      quote = c;
      any = true;
      continue;
    } else if (c == ' ') {
      if (any) words.push_back(std::move(word));
      word.clear();
      any = false;
      continue;
    }
#ifndef _WIN32
    if (c == '\\' && quote != '\'' && i + 1 < value.size()) c = value[++i];
#endif
    word += c;
    any = true;
  }
  if (any) words.push_back(std::move(word));
  return words;
}

std::vector<std::string> include_folders(std::string_view includes) {
  std::vector<std::string> folders;
  bool next = false;
  for (std::string& word : build_words(includes)) {
    if (next) {
      folders.push_back(std::move(word));
      next = false;
      continue;
    }
    for (const std::string_view flag : {"-isystem", "-external:I", "/external:I", "-imsvc", "-I",
                                        "/I"}) {
      if (!word.starts_with(flag)) continue;
      if (word.size() == flag.size()) {
        next = true;
      } else {
        folders.push_back(word.substr(flag.size()));
      }
      break;
    }
  }
  return folders;
}

std::vector<std::string> linked_libraries(std::string_view link_flags, std::string_view link_path,
                                          std::string_view link_libraries) {
  std::vector<std::string> folders;
  std::vector<std::string> named;
  for (const std::string_view value : {link_flags, link_path, link_libraries}) {
    for (std::string& word : build_words(value)) {
      if (word.starts_with("-L") || word.starts_with("-LIBPATH:")) {
        folders.push_back(word.substr(word.starts_with("-LIBPATH:") ? 9 : 2));
      } else if (word.starts_with("-l") && word.size() > 2) {
        named.push_back(std::move(word));
      } else if (fs::path(word).is_absolute() && library_stem(word)) {
        named.push_back(std::move(word));
      }
    }
  }
  std::error_code error;
  for (std::string& name : named) {
    if (!name.starts_with("-l")) continue;
    const std::string stem = name.substr(2);
    for (const std::string& folder : folders) {
      bool found = false;
      for (const std::string& file : {"lib" + stem + ".so", "lib" + stem + ".dylib",
                                      "lib" + stem + ".tbd", "lib" + stem + ".a", stem + ".lib"}) {
        if (!fs::exists(fs::path(folder) / file, error)) continue;
        name = (fs::path(folder) / file).generic_string();
        found = true;
        break;
      }
      if (found) break;
    }
  }
  return named;
}

std::vector<std::string> linked_by_name(std::string_view ninja) {
  std::vector<std::string> names;
  each_statement(ninja, [&](const BuildStatement& statement) {
    for (const std::string& word : build_words(statement.link_libraries)) {
      std::string_view name = word;
      if (name.starts_with("-l")) {
        name.remove_prefix(2);
      } else if (name.ends_with(".lib") && name.find_first_of("/\\:") == std::string_view::npos) {
        name.remove_suffix(4);
      } else {
        continue;
      }
      if (!name.empty() && std::ranges::find(names, name) == names.end()) names.emplace_back(name);
    }
  });
  return names;
}

// --- The store's libraries ---------------------------------------------------------------------

std::vector<StoreLibrary> store_libraries(const fs::path& project_root, const fs::path& build_dir) {
  std::vector<StoreLibrary> out;
  const auto prefixes = recorded_prefixes(
      project_root,
      build_dir.filename() == "release" ? ProfileName::release : ProfileName::dev);
  if (!prefixes) return out;
  for (const fs::path& prefix : *prefixes) {
    const auto text = read_file(prefix / names::entry_meta);
    if (!text) continue;
    auto meta = parse_meta(*text);
    if (!meta) continue;
    StoreLibrary library{real_path(prefix), std::move(*meta), {}};
    for (const char* folder : {"lib", "lib64"}) {
      std::error_code error;
      for (fs::directory_iterator it(prefix / folder, error), end; !error && it != end;
           it.increment(error)) {
        if (auto stem = library_stem(it->path())) library.stems.insert(std::move(*stem));
      }
    }
    out.push_back(std::move(library));
  }
  return out;
}

// --- What a build uses -------------------------------------------------------------------------

namespace {

// Libraries of the C library and the compiler: a store library of the same name is another.
bool of_the_system(const std::string& stem) {
  static constexpr std::array<std::string_view, 8> names = {"c",    "m",       "dl",     "rt",
                                                            "util", "pthread", "stdc++", "gcc_s"};
  return std::ranges::find(names, stem) != names.end();
}

class Uses {
public:
  Uses(const fs::path& project_root, const fs::path& build_dir,
       const std::vector<StoreLibrary>& libraries, const PackageNamer& package_namer)
      : root(real_path(project_root)), build(real_path(build_dir)), store(libraries),
        namer(package_namer) {}

  std::vector<UsedPackage> packages;

  void add(const Request& request) {
    // The lookup of every dependency that mud adds to the project's configure says nothing.
    if (request.depth == 0) {
      // <folder>/build/<profile> and <folder>/gen.
      const fs::path generated = build.parent_path().parent_path() / "gen";
      outer = under(generated, real_path(request.from)) ? nullptr : &request;
      if (!outer) return;
    }
    if ((!own_lookup(request) && !part_of_outer(request)) || tool_from_platform(request)) return;
    const StoreLibrary* known = library_named(request.package, request.name);
    for (const std::string& name : request.names) {
      if (!known) known = library_named({}, name);
    }
    if (request.answer == Request::Answer::store) {
      if (known) row(known->meta.name, request.name).store.push_back({Way::Kind::find_package, request.name, {}});
      return;
    }
    if (request.kind != Request::Kind::find_package ||
        request.answer != Request::Answer::machine || !request.found) {
      return;
    }
    std::string package;
    if (known) {
      package = known->meta.name;
    } else if (namer.index && namer.map) {
      if (auto mapped = namer.map->package_for_find(request.name, request.names)) {
        package = *mapped;
      } else if (namer.index->find(lowered(request.name))) {
        package = lowered(request.name);
      }
    }
    found({Way::Kind::find_package, request.name, {}}, request.where, package,
          lowered(request.name));
  }

  void add(const FoundModule& module) {
    // As a find_package nested in the package's config file: the library's lookup.
    if (!module.library.empty()) return;
    std::string package;
    if (const StoreLibrary* known = library_named({}, module.name)) {
      package = known->meta.name;
    } else if (auto named = namer.package_for(module.name, MissingLookup::Kind::pkg_config)) {
      package = *named;
    }
    found({Way::Kind::pkg_config, module.name, {}}, module.prefix, package, lowered(module.name));
  }

  void add(const std::string& variable, const std::string& value) {
    const std::string base = variable_base(variable);
    const auto stem = library_stem(value);
    std::string package;
    if (const StoreLibrary* known = stem ? library_with(*stem) : nullptr) {
      package = known->meta.name;
    } else if (const StoreLibrary* named = library_named({}, base)) {
      package = named->meta.name;
    } else if (base != lowered(variable) || stem) {
      auto mapped = namer.package_for(base, MissingLookup::Kind::library);
      if (!mapped && stem) mapped = namer.package_for(*stem, MissingLookup::Kind::library);
      if (mapped) package = *mapped;
    }
    found({Way::Kind::variable, variable, {}}, value, package, base);
  }

  // What the build compiles and links with, for the libraries of the store only.
  void add_build(std::string_view ninja) {
    std::set<std::string_view> compiled;
    std::set<std::array<std::string_view, 3>> links;
    each_statement(ninja, [&](const BuildStatement& statement) {
      if (!statement.includes.empty()) compiled.insert(statement.includes);
      if (!statement.link_libraries.empty()) {
        links.insert({statement.link_flags, statement.link_path, statement.link_libraries});
      }
    });
    std::set<std::string> files;
    for (const std::string_view includes : compiled) {
      for (std::string& folder : include_folders(includes)) files.insert(std::move(folder));
    }
    for (const std::string& folder : files) {
      // One that ends in `/.` mud put there itself (search_first_text): whether anything is read
      // from it, add_read tells.
      if (!fs::path(folder).is_absolute() || folder.ends_with("/.") ||
          folder.ends_with("\\.")) {
        continue;
      }
      if (const StoreLibrary* library = library_at(folder)) {
        row(library->meta.name, library->meta.name).store.push_back({Way::Kind::include, folder, {}});
      }
    }
    files.clear();
    for (const auto& [flags, path, libraries] : links) {
      for (std::string& file : linked_libraries(flags, path, libraries)) {
        files.insert(std::move(file));
      }
    }
    for (const std::string& file : files) {
      const bool unresolved = file.starts_with("-l");
      if (const StoreLibrary* library = unresolved ? nullptr : library_at(file)) {
        row(library->meta.name, library->meta.name).store.push_back({Way::Kind::link, file, {}});
        continue;
      }
      const auto stem = unresolved ? std::optional(lowered(file.substr(2))) : library_stem(file);
      const StoreLibrary* library = stem && !of_the_system(*stem) ? library_with(*stem) : nullptr;
      if (!library) continue;
      Way way{Way::Kind::link, file, {}};
      if (!unresolved) {
        const Place place = place_of(root, file);
        // One the project or another build made is not the machine's.
        if (!place.machine || place.source.starts_with("a build folder")) continue;
        way.place = place.source;
      }
      row(library->meta.name, library->meta.name).machine.push_back(std::move(way));
    }
  }

  // The headers the compilers read, by Ninja's log of them, for a library that nothing the build
  // compiles or links with names: the compiler finds a dependency's headers without that.
  void add_read(std::string_view log) {
    for (const StoreLibrary& library : store) {
      const auto known = rows.find(library.meta.name);
      if (known != rows.end() &&
          std::ranges::any_of(packages[known->second].store, [](const Way& way) {
            return way.kind == Way::Kind::include || way.kind == Way::Kind::link;
          })) {
        continue;
      }
      if (log.contains("/" + library.prefix.filename().generic_string() + "/include/")) {
        row(library.meta.name, library.meta.name)
            .store.push_back(
                {Way::Kind::include, (library.prefix / "include").generic_string(), {}});
      }
    }
  }

private:
  fs::path root;
  fs::path build;
  const std::vector<StoreLibrary>& store;
  const PackageNamer& namer;
  std::map<std::string, std::size_t> rows;
  const Request* outer = nullptr; // the project's lookup that the nested ones after it are part of

  // A part of a library split over several packages, which the project asks for as a component:
  // Qt6LinguistTools, of qttools, in its lookup of Qt6.
  bool part_of_outer(const Request& request) const {
    return outer && own_lookup(*outer) && request.depth == 1 &&
           request.kind == Request::Kind::find_package &&
           outer->kind == Request::Kind::find_package &&
           outer->answer == Request::Answer::store && request.answer == Request::Answer::store &&
           (lowered(request.name).starts_with(lowered(outer->name)) ||
            std::ranges::any_of(outer->names, [&](const std::string& name) {
              return lowered(request.name).starts_with(lowered(name));
            }));
  }

  const StoreLibrary* library_at(const fs::path& path) const {
    const fs::path real = real_path(path);
    const auto it = std::ranges::find_if(
        store, [&](const StoreLibrary& library) { return under(library.prefix, real); });
    return it == store.end() ? nullptr : &*it;
  }

  const StoreLibrary* library_with(const std::string& stem) const {
    const auto it = std::ranges::find_if(
        store, [&](const StoreLibrary& library) { return library.stems.contains(stem); });
    return it == store.end() ? nullptr : &*it;
  }

  // The entry of `package` when that is given, else the one `name` means: its own name, a CMake
  // package it installs, or what the index calls it.
  const StoreLibrary* library_named(const std::string& package, const std::string& name) const {
    if (store.empty()) return nullptr;
    std::vector<std::string> names = {package};
    if (package.empty()) {
      names = candidates(name);
      if (namer.map) {
        if (const auto mapped = namer.map->package_for_find(name)) names.push_back(*mapped);
      }
    }
    for (const StoreLibrary& library : store) {
      if (std::ranges::find(names, library.meta.name) != names.end() ||
          (package.empty() &&
           std::ranges::any_of(library.meta.packages, [&](const ExportedPackage& exported) {
             return lowered(exported.find) == lowered(name);
           }))) {
        return &library;
      }
    }
    return nullptr;
  }

  UsedPackage& row(const std::string& package, const std::string& name, std::string key = {}) {
    if (!package.empty()) key = package;
    const auto [it, added] = rows.emplace(std::move(key), packages.size());
    if (added) packages.push_back({name, package, {}, {}});
    return packages[it->second];
  }

  void found(Way way, const std::string& where, const std::string& package,
             const std::string& key) {
    if (!where.empty()) {
      if (const StoreLibrary* library = library_at(where)) {
        row(library->meta.name, way.name).store.push_back(std::move(way));
        return;
      }
      const Place place = place_of(root, where);
      // What this build itself makes is the project's (ITK's lookup of the zlib it brings along).
      if (!place.machine ||
          (place.source.starts_with("a build folder") && under(build, real_path(where)))) {
        return;
      }
      way.place = way.kind == Way::Kind::variable && place.source.starts_with("this machine")
                      ? "this machine: " + fs::path(where).generic_string()
                      : place.source;
    }
    row(package, way.name, key).machine.push_back(std::move(way));
  }
};

// The folder a place names, less the file a variable's names: what makes two places the same.
std::string place_key(const Way& way) {
  if (way.kind != Way::Kind::variable || !way.place.starts_with("this machine: ")) return way.place;
  return place_of(fs::path(), way.place.substr(14)).source;
}

} // namespace

std::vector<UsedPackage> used_packages(const fs::path& project_root, const Lookups& lookups,
                                       const std::vector<StoreLibrary>& store,
                                       const PackageNamer& namer) {
  Uses uses(project_root, lookups.build_dir, store, namer);
  for (const Request& request : lookups.requests) uses.add(request);
  for (const FoundModule& module : lookups.modules) uses.add(module);
  for (const auto& [variable, value] : lookups.variables) uses.add(variable, value);
  if (!store.empty()) {
    const std::string ninja = read_file(lookups.build_dir / "build.ninja").value_or("");
    uses.add_build(ninja);
    uses.add_read(read_file(lookups.build_dir / ".ninja_deps").value_or(""));
  }
  return std::move(uses.packages);
}

std::string machine_places(const UsedPackage& used) {
  std::string text;
  std::set<std::string> seen;
  for (const Way& way : used.machine) {
    if (way.place.empty() || !seen.insert(place_key(way)).second) continue;
    std::string place = way.place;
    if (way.kind == Way::Kind::pkg_config && place.starts_with("this machine: ")) {
      place = "pkg-config: " + place.substr(14);
    }
    text += (text.empty() ? "" : " and ") + place;
  }
  if (!text.empty()) return text;
  return !used.machine.empty() && used.machine.front().kind == Way::Kind::pkg_config
             ? "pkg-config"
             : "this machine";
}

std::string way_text(const Way& way) {
  switch (way.kind) {
  case Way::Kind::find_package:
    return "find_package of " + ticked(way.name);
  case Way::Kind::pkg_config:
    return "pkg-config module " + ticked(way.name);
  case Way::Kind::variable:
    return "its own find of " + ticked(way.name);
  case Way::Kind::link:
    return "the linked library " + ticked(way.name);
  case Way::Kind::include:
    return "the include folder " + ticked(way.name);
  }
  return {};
}

std::optional<Taken> taken(const std::string& dependency, const std::vector<StoreLibrary>& store,
                           const std::vector<UsedPackage>& used) {
  const auto library = std::ranges::find_if(store, [&](const StoreLibrary& one) {
    return one.meta.name == dependency;
  });
  if (library == store.end()) return std::nullopt;
  Taken out;
  const auto row = std::ranges::find(used, dependency, &UsedPackage::package);
  if (row == used.end()) return out;
  out.store = !row->store.empty();
  const auto by = [&](Way::Kind kind) {
    return std::ranges::find(row->store, kind, &Way::kind) != row->store.end();
  };
  out.unlinked = out.store && !library->stems.empty() && !by(Way::Kind::link);
  out.headers = by(Way::Kind::include);
  out.machine = row->machine;
  return out;
}

std::string taken_text(const std::string& dependency, const Taken& taken) {
  if (taken.machine.empty()) {
    return taken.store ? std::string()
                       : ticked(dependency) +
                             " is in mud.toml, but nothing in the project's build uses it";
  }
  // How the project looks it up says more than the file that comes of it.
  std::vector<std::string> ways;
  for (const bool links : {false, true}) {
    if (links && !ways.empty()) break;
    for (const Way& way : taken.machine) {
      if ((way.kind == Way::Kind::link) == links) ways.push_back(way_text(way));
    }
  }
  std::string text = ticked(dependency) + " is in mud.toml, but the project " +
                     (taken.store ? "also" : "still") + " takes it from this machine through ";
  for (std::size_t i = 0; i < ways.size(); ++i) text += (i == 0 ? "" : ", ") + ways[i];
  return text;
}

namespace {

// Whether the CMake package of this machine in the folder or file `where` links the targets of the
// package `name` (`Qt6::Core`), or asks that all it is linked with agree on a property of it
// (SDL2_mixer's INTERFACE_SDL2_SHARED).
bool made_for(const fs::path& where, const std::string& name) {
  std::error_code error;
  const fs::path folder = fs::is_directory(where, error) ? where : where.parent_path();
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    if (it->path().extension() != ".cmake") continue;
    const std::string text = read_file(it->path()).value_or("");
    for (const std::string& sign : {name + "::", "INTERFACE_" + name + "_"}) {
      for (std::size_t at = text.find(sign); at != std::string::npos; at = text.find(sign, at + 1)) {
        const char before = at == 0 ? ' ' : text[at - 1];
        if (!std::isalnum(static_cast<unsigned char>(before)) && before != '_') return true;
      }
    }
  }
  return false;
}

} // namespace

std::vector<MovesAlong> moves_along(const std::vector<Request>& requests, const NameMap& map,
                                    const std::set<std::string>& added,
                                    const std::set<std::string>& known) {
  std::vector<MovesAlong> found;
  std::set<std::string> moved = added;
  const auto take = [&](const std::string& package, const std::string& with, std::string why) {
    if (known.contains(package) || map.elsewhere.contains(package)) return;
    if (moved.insert(package).second) found.push_back({package, with, std::move(why)});
  };
  // The names the project asks an added package by, with the package.
  std::map<std::string, std::string> names;
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::find_package || !own_lookup(request)) continue;
    const auto package = map.package_for_find(request.name, request.names);
    if (!package || !added.contains(*package)) continue;
    // The one of its names the package goes by: Qt6 of find_package(QT NAMES Qt6 Qt5).
    const auto named = std::ranges::find_if(request.names, [&](const std::string& other) {
      return map.package_for_find(other) == package;
    });
    const std::string name = named == request.names.end() ? request.name : *named;
    names.emplace(name, *package);
    for (const std::string& part : request.components) {
      const auto provider = map.package_for_find(name + part);
      if (provider && *provider != *package) {
        take(*provider, *package, "the project asks " + ticked(name) + " for " + ticked(part));
      }
    }
  }
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::find_package || !own_lookup(request) || !request.found ||
        request.answer != Request::Answer::machine || request.where.empty()) {
      continue;
    }
    const auto package = map.package_for_find(request.name, request.names);
    if (!package) continue;
    for (const auto& [name, with] : names) {
      if (request.name.size() > name.size() && request.name.starts_with(name) &&
          made_for(request.where, name)) {
        take(*package, with, "this machine's " + ticked(request.name) + " is made for its own " +
                                 ticked(name));
      }
    }
  }
  return found;
}

std::vector<MovesAlong> packages_along(const fs::path& project_root,
                                       const std::vector<std::string>& names) {
  // Of a `.mud` that is not mud's own nothing is read.
  if (const auto own = own_project_dir(project_root); !own || !*own) return {};
  const PackageNamer namer;
  const auto last = last_configure(project_root, namer);
  if (!last || !namer.map) return {};
  std::set<std::string> added;
  for (const std::string& name : names) added.insert(name.substr(0, name.find('@')));
  std::set<std::string> known;
  std::error_code error;
  if (fs::is_regular_file(project_root / names::manifest, error)) {
    const auto manifest = load_manifest(project_root / names::manifest);
    if (!manifest) return {}; // the add says what is wrong with it
    for (const auto* deps : {&manifest->dependencies, &manifest->dev_dependencies,
                             &manifest->overrides}) {
      for (const Dependency& dep : *deps) known.insert(dep.name);
    }
  }
  return moves_along(last->requests, *namer.map, added, known);
}

namespace {

// Whether the CMake package of this machine in the folder or file `where` takes no other first
// number of its version than its own: the version file compares it (CMake writes that for
// SameMajorVersion and SameMinorVersion, and nothing of the kind for AnyNewerVersion).
bool strict_about_major(const fs::path& where) {
  std::error_code error;
  const fs::path folder = fs::is_directory(where, error) ? where : where.parent_path();
  for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
    const std::string name = lowered(it->path().filename().string());
    if ((name.ends_with("configversion.cmake") || name.ends_with("config-version.cmake")) &&
        read_file(it->path()).value_or("").find("PACKAGE_FIND_VERSION_MAJOR") !=
            std::string::npos) {
      return true;
    }
  }
  return false;
}

} // namespace

VersionAsked version_asked(const fs::path& project_root, const std::vector<std::string>& names) {
  VersionAsked out;
  if (const auto own = own_project_dir(project_root); !own || !*own) return out;
  const PackageNamer namer;
  const auto last = last_configure(project_root, namer);
  if (!last || !namer.map) return out;
  const auto first = [](std::string_view version) {
    return std::string(version.substr(0, version.find_first_of(".-+")));
  };
  for (const Request& request : last->requests) {
    if (request.kind != Request::Kind::find_package || !own_lookup(request) || !request.found ||
        request.answer != Request::Answer::machine || request.version.empty()) {
      continue;
    }
    const auto package = namer.map->package_for_find(request.name, request.names);
    if (!package || std::ranges::find(names, *package) == names.end()) continue;
    const auto known = namer.map->versions.find(*package);
    const std::string asked = first(request.version);
    if (known == namer.map->versions.end() || known->second.empty() ||
        first(known->second.back()) == asked) {
      continue;
    }
    const std::string tool(names::tool);
    const std::string module = "Find" + request.name + ".cmake";
    if (std::ranges::any_of(project_cmake_files(project_root), [&](const fs::path& file) {
          return file.filename() == module;
        })) {
      out.doubts.push_back("the project asks CMake for " + ticked(request.name) + " " +
                           request.version + ", and " + tool + " has " + *package + " " +
                           known->second.back() + ": whether its own " + module +
                           " takes that shows only when all is built; " +
                           ticked(tool + " remove " + *package) + " undoes the add");
      continue;
    }
    if (request.where.empty() || !strict_about_major(request.where)) continue;
    const std::string& newest = known->second.back();
    const std::string asks = "the project asks CMake for " + ticked(request.name) + " " +
                             request.version;
    std::string fits;
    for (const std::string& version : known->second) { // oldest first
      if (first(version) == asked) fits = version;
    }
    if (!fits.empty()) {
      out.refused = Error{asks + ", which " + ticked(*package) + " " + newest + " is not",
                   tool + " add " + *package + "@" + fits};
      return out;
    }
    out.refused = Error{asks + ", and the index has no version " + asked + " of " + ticked(*package),
                 "it can stay on this machine, and other libraries still move to " + tool + "; " +
                     ticked(tool + " add " + *package + "@" + newest) + " adds " + newest +
                     " all the same",
                 exit_failure, /*index_lacks=*/true};
    return out;
  }
  return out;
}

std::string mixed_copies_help(std::string_view output, const PackageNamer& namer) {
  const std::size_t at = output.find("The INTERFACE_");
  if (at == std::string_view::npos) return {};
  std::string text; // as one line: CMake breaks it anywhere
  for (const char c : output.substr(at, 600)) {
    const bool space = std::isspace(static_cast<unsigned char>(c)) != 0;
    if (!space) {
      text += c;
    } else if (!text.ends_with(' ')) {
      text += ' ';
    }
  }
  const std::size_t open = text.find(" property of \"");
  if (open == std::string::npos) return {};
  const std::size_t start = open + 14;
  const std::size_t close = text.find('"', start);
  if (close == std::string::npos || !text.substr(close).starts_with("\" does not agree")) return {};
  const std::string target = text.substr(start, close - start);
  std::string help = ticked(target) + " was made for this machine's copy of a library that is now "
                                      "mud's: the two have to move together";
  if (const auto package = namer.map ? namer.map->package_for_find(target.substr(0, target.find("::")))
                                     : std::nullopt) {
    help += ": " + std::string(names::tool) + " add " + *package;
  }
  return help;
}

std::string made_for_help(std::string_view output, const std::vector<Request>& requests,
                          const std::vector<StoreLibrary>& store,
                          const std::set<std::string>& moved,
                          const std::set<std::string>& dependencies, const PackageNamer& namer) {
  if (!namer.map) return {};
  const std::string said = lowered(output);
  for (const Request& request : requests) {
    if (request.kind != Request::Kind::find_package || !own_lookup(request) || !request.found ||
        request.answer != Request::Answer::machine || request.where.empty() ||
        !said.contains(lowered(request.name))) {
      continue;
    }
    const auto package = namer.map->package_for_find(request.name, request.names);
    if (!package || dependencies.contains(*package)) continue;
    for (const StoreLibrary& library : store) {
      if (!moved.contains(library.meta.name)) continue;
      for (const ExportedPackage& exported : library.meta.packages) {
        if (!made_for(request.where, exported.find)) continue;
        return ticked(request.name) + " of this machine was made for this machine's " +
               ticked(library.meta.name) + ", and may not go with " + std::string(names::tool) +
               "'s: " + std::string(names::tool) + " add " + *package;
      }
    }
  }
  return {};
}

std::string missing_target_help(std::string_view output, const PackageNamer& namer,
                                const std::set<std::string>& dependencies) {
  // "Target "app" links to:", an empty line, the target, an empty line, "but the target was not
  // found." The lines are indented.
  const std::size_t end = output.find("but the target was not found");
  if (end == std::string_view::npos || !namer.map) return {};
  std::string_view before = output.substr(0, end);
  while (!before.empty() && std::isspace(static_cast<unsigned char>(before.back()))) {
    before.remove_suffix(1);
  }
  const std::string_view target = before.substr(before.find_last_of(" \t\n") + 1);
  const std::size_t colons = target.find("::");
  if (colons == std::string_view::npos) return {};
  const auto package = namer.package_for(target.substr(0, colons), MissingLookup::Kind::find_package);
  if (!package || !dependencies.contains(*package)) return {};
  return "the project links " + ticked(target) + ", which " + std::string(names::tool) + "'s " +
         ticked(*package) + " does not have";
}

std::string machine_use_text(std::size_t packages, std::size_t downloads) {
  std::string text;
  if (packages > 0) {
    text = std::to_string(packages) + (packages == 1 ? " package" : " packages") +
           " from this machine";
  }
  if (downloads > 0) {
    text += (text.empty() ? "" : " and ") + std::to_string(downloads) +
            (downloads == 1 ? " file" : " files") + " its configure downloads, with no hash";
  }
  return text;
}

} // namespace mud
