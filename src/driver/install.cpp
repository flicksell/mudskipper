#include "driver/install.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>
#include <utility>

#include "deps/unbuilt.hpp"
#include "driver/beside.hpp"
#include "gen/gen.hpp"
#include "inspect/inspect.hpp"
#include "toolchain/toolchain.hpp"
#include "util/cmake_text.hpp"
#include "util/filelock.hpp"
#include "util/fs.hpp"
#include "util/hash.hpp"
#include "util/log.hpp"
#include "util/names.hpp"
#include "util/process.hpp"
#include "util/project_dir.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// Letters and digits in lower case: `Catch2::Catch2WithMain` and `catch2-with-main` have one part
// in common.
std::string bare(std::string_view name) {
  std::string out;
  for (const unsigned char c : name) {
    if (std::isalnum(c) != 0) out += static_cast<char>(std::tolower(c));
  }
  return out;
}

// The pkg-config modules of an entry that mean what the project links of it: its only one, else
// those named as the package, as a CMake package of it, or as a linked target.
std::vector<std::string> modules_of(const ResolvedPackage& package) {
  std::vector<std::string> all;
  for (const std::string& dir : package.meta.pkgconfig_dirs) {
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(package.prefix / dir, error)) {
      if (entry.path().extension() == ".pc") all.push_back(entry.path().stem().string());
    }
  }
  std::ranges::sort(all);
  all.erase(std::ranges::unique(all).begin(), all.end());
  if (all.size() < 2) return all;
  std::set<std::string> wanted = {bare(package.name), "lib" + bare(package.name)};
  for (const ExportedPackage& exported : package.meta.packages) wanted.insert(bare(exported.find));
  for (const std::string& target : package.link_targets) {
    wanted.insert(bare(target));
    wanted.insert(bare(std::string_view(target).substr(target.rfind(':') + 1)));
  }
  std::erase_if(all, [&](const std::string& module) { return !wanted.contains(bare(module)); });
  return all;
}

// The names for `-l` of the libraries in an entry.
std::vector<std::string> libraries_of(const fs::path& prefix) {
  std::set<std::string> names;
  for (const char* folder : {"lib", "lib64"}) {
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(prefix / folder, error)) {
      const std::string extension = entry.path().extension().string();
      std::string name = entry.path().stem().string();
      if (extension == ".lib") {
        names.insert(name);
      } else if ((extension == ".a" || extension == ".so" || extension == ".dylib") &&
                 name.starts_with("lib")) {
        // libfoo.1.dylib is what libfoo.dylib leads to.
        if (extension != ".dylib" || !fs::path(name).has_extension() ||
            !fs::exists(entry.path().parent_path() / (fs::path(name).stem().string() + ".dylib"), error)) {
          names.insert(name.substr(3));
        }
      }
    }
  }
  return {names.begin(), names.end()};
}

// A header by which the entry's include folder is known: one named after the package, else the
// first of those nearest to the top.
std::string header_of(const ResolvedPackage& package) {
  std::string best;
  const auto rank = [&](const std::string& file) {
    return std::pair(bare(fs::path(file).stem().string()) != bare(package.name),
                     std::ranges::count(file, '/'));
  };
  for (const std::string& file : list_files(package.prefix / "include")) {
    if (best.empty() || rank(file) < rank(best)) best = file;
  }
  return best;
}

// A `mud.toml` library, which its own `mud install` gives a CMake package and a .pc file.
bool is_mud_library(const ResolvedPackage& package) {
  std::error_code error;
  if (!fs::is_regular_file(package.source_dir / names::manifest, error)) return false;
  const auto manifest = load_manifest(package.source_dir / names::manifest);
  return manifest && !manifest->root;
}

struct Part {
  std::string name;
  fs::path dir;          // the build folder whose rules run
  std::string component; // only these; empty for all
};

// Every member that `name` uses, and what those use in turn.
std::set<std::string> used_by(const Workspace& workspace, const std::string& name) {
  std::set<std::string> used;
  std::vector<std::string> open = {name};
  while (!open.empty()) {
    const Member* member = workspace.find(open.back());
    open.pop_back();
    for (const std::string& next : member->uses) {
      if (used.insert(next).second) open.push_back(next);
    }
  }
  return used;
}

bool is_shared(const Package& package) {
  return package.library && package.library->lib_type == LibType::shared_lib;
}

// Which folders of a workspace's build to install from: the chosen members whole, all when none is
// chosen, and the library of those they use where it is needed: a shared one is loaded, and the
// CMake package of a library looks up those it uses.
std::vector<Part> parts_of(const Workspace& workspace, const std::vector<Package>& packages,
                           const std::vector<std::string>& chosen, const fs::path& build_dir) {
  std::map<std::string, const Package*> package_of;
  std::set<std::string> whole(chosen.begin(), chosen.end());
  for (std::size_t i = 0; i < packages.size(); ++i) {
    package_of[workspace.members[i].manifest.name] = &packages[i];
    if (chosen.empty()) whole.insert(workspace.members[i].manifest.name);
  }
  std::set<std::string> parts = whole;
  std::vector<std::string> open(whole.begin(), whole.end());
  while (!open.empty()) {
    const std::string name = std::move(open.back());
    open.pop_back();
    for (const std::string& used : used_by(workspace, name)) {
      if ((package_of[name]->library || is_shared(*package_of[used])) &&
          parts.insert(used).second) {
        open.push_back(used);
      }
    }
  }
  std::vector<Part> out;
  for (const std::size_t i : workspace.dependencies_first()) {
    const std::string& name = workspace.members[i].manifest.name;
    if (parts.contains(name)) {
      out.push_back({name, build_dir / member_part(name), whole.contains(name) ? "" : "mud-library"});
    }
  }
  return out;
}

// The script that CMake runs: the rules of each part, then the list of all they installed.
std::string script_text(const std::vector<Part>& parts, const fs::path& manifest) {
  std::string out;
  for (const Part& part : parts) {
    out += part.component.empty()
               ? "unset(CMAKE_INSTALL_COMPONENT)\n"
               : "set(CMAKE_INSTALL_COMPONENT " + cmake_quoted(part.component) + ")\n";
    out += "include(" + cmake_quoted((part.dir / "cmake_install.cmake").generic_string()) + ")\n";
  }
  return out + "list(REMOVE_DUPLICATES CMAKE_INSTALL_MANIFEST_FILES)\n"
               "list(JOIN CMAKE_INSTALL_MANIFEST_FILES \"\\n\" files)\n"
               "file(WRITE " + cmake_quoted(manifest.generic_string()) + " \"${files}\\n\")\n";
}

// The libraries of [dependencies] that mud does not build.
std::set<std::string> linked_unbuilt(const Manifest& manifest) {
  std::set<std::string> names;
  for (const Unbuilt& library : manifest.unbuilt) {
    if (!library.dev && library.used_here()) names.insert(library.name);
  }
  return names;
}

// Says which libraries of this machine what was installed needs: they stay where they are.
void say_left(const fs::path& build_dir, const std::set<std::string>& linked) {
  for (const FoundUnbuilt& found : read_found_unbuilt(build_dir / names::project_hook_dir)) {
    const bool inside = !found.files.empty() &&
                        std::ranges::all_of(found.files, [](const std::string& file) { return file.ends_with(".a"); });
    // What Apple's SDK has a stub of, such as its zlib, is on every Mac.
    const bool everywhere = !found.files.empty() && std::ranges::all_of(found.files, [](const std::string& file) {
      return file.ends_with(".tbd") && file.find(".sdk/") != std::string::npos;
    });
    if (found.origin == FoundUnbuilt::Origin::machine && linked.contains(found.name) && !inside && !everywhere) {
      status("Leaving", found.name + " out: it is this machine's" +
                            (found.folder.empty() ? "" : " (" + found.folder + ")") +
                            ", and has to be installed wherever this is used");
    }
  }
}

std::vector<std::string> lines_of(const fs::path& file) {
  std::vector<std::string> lines;
  std::string text = read_file(file).value_or("");
  for (std::size_t at = 0; at < text.size();) {
    const std::size_t end = std::min(text.find('\n', at), text.size());
    std::string line = text.substr(at, end - at);
    if (line.ends_with('\r')) line.pop_back(); // CMake writes text as the system does
    if (!line.empty()) lines.push_back(std::move(line));
    at = end + 1;
  }
  return lines;
}

// Of a file that was installed: what tells whether it is still the same one.
std::string stamp_of(const fs::path& file) {
  std::error_code error;
  if (fs::is_symlink(file, error)) return "to " + fs::read_symlink(file, error).generic_string();
  const auto size = fs::file_size(file, error);
  if (error) return "-";
  return std::to_string(size) + " " +
         std::to_string(static_cast<long long>(fs::last_write_time(file, error).time_since_epoch().count()));
}

// Takes away what the last install of the same `parts` into `root` put there and this one, of `files`,
// did not: a file that the project no longer has would be given to people for ever. What has changed
// since is somebody's own and stays, and so does what other members of the workspace put there. What is
// known of it is in `records`, one list for each place and parts: a line for a file and one for its
// stamp.
Result<void> remove_left_over(const fs::path& records, const fs::path& root, const std::string& parts,
                              const std::vector<fs::path>& files) {
  const std::string place = sha256_hex(root.generic_string()).substr(0, 16) + "-";
  const fs::path record = records / (place + sha256_hex(parts).substr(0, 16) + ".txt");
  std::set<std::string> kept;
  for (const fs::path& file : files) kept.insert(file.generic_string());
  std::error_code error;
  for (const fs::directory_entry& other : fs::directory_iterator(records, error)) {
    if (other.path() == record || !other.path().filename().string().starts_with(place)) continue;
    const std::vector<std::string> lines = lines_of(other.path());
    for (std::size_t i = 0; i < lines.size(); i += 2) kept.insert(lines[i]);
  }
  const std::vector<std::string> before = lines_of(record);
  for (std::size_t i = 0; i + 1 < before.size(); i += 2) {
    const fs::path file = before[i];
    if (kept.contains(before[i]) || stamp_of(file) != before[i + 1]) continue;
    // `Level.txt` and `level.txt` are one file on some disks.
    const auto is_it = [&](const fs::path& one) { return fs::equivalent(file, one, error); };
    if (!fs::is_symlink(file, error) && std::ranges::any_of(files, is_it)) continue;
    if (!fs::remove(file, error)) continue;
    detail("removed " + file.string() + ", which an earlier install put there");
    // The folders that it leaves empty: remove() refuses the others.
    for (fs::path folder = file.parent_path(); folder != root && fs::remove(folder, error);) {
      folder = folder.parent_path();
    }
  }
  std::string text;
  for (const fs::path& file : files) text += file.generic_string() + '\n' + stamp_of(file) + '\n';
  fs::create_directories(records, error);
  return write_file(record, text);
}

// What a file is shown as: itself, or the folder it is counted in.
std::string shown_as(const std::string& file) {
  const std::size_t bundle = file.find(".app/");
  if (bundle != std::string::npos) return file.substr(0, bundle + 4);
  for (const std::string_view many : {"include/", "lib/cmake/", "share/", "bin/"}) {
    if (!file.starts_with(many)) continue;
    const std::size_t slash = file.find('/', many.size());
    return slash == std::string::npos ? file : file.substr(0, slash + 1);
  }
  return file;
}

// One line for each file, or for each folder of headers and the like. `copies` are the shared
// libraries of the store among them; the links beside those are not worth one.
void say_installed(const std::vector<std::string>& files, const std::set<std::string>& copies) {
  const auto beside_copy = [&](const std::string& file) {
    return !copies.empty() && !copies.contains(file) &&
           fs::path(file).parent_path() == fs::path(*copies.begin()).parent_path() &&
           file.starts_with("lib/");
  };
  std::vector<std::pair<std::string, std::size_t>> shown;
  for (const std::string& file : files) {
    detail(file);
    if (beside_copy(file)) continue;
    const std::string as = shown_as(file);
    if (auto found = std::ranges::find(shown, as, &std::pair<std::string, std::size_t>::first);
        found != shown.end()) {
      ++found->second;
    } else {
      shown.emplace_back(as, 1);
    }
  }
  for (const auto& [name, count] : shown) {
    std::string text = name;
    if (name.ends_with('/')) {
      text += " (" + std::to_string(count) + (count == 1 ? " file)" : " files)");
    } else if (copies.contains(name)) {
      text += ": a shared library, loaded from there";
    }
    status("Installing", text);
  }
}

} // namespace

namespace {
void add_with_links(std::vector<fs::path>& out, const fs::path& library) {
  out.push_back(library);
  std::error_code error;
  for (const fs::directory_entry& entry : fs::directory_iterator(library.parent_path(), error)) {
    if (entry.path() != library && fs::equivalent(entry.path(), library, error)) {
      out.push_back(entry.path());
    }
  }
}

bool is_shared_file(const std::string& file) {
  const std::string name = fs::path(file).filename().string();
  return name.ends_with(".so") || name.find(".so.") != std::string::npos ||
         name.ends_with(".dylib") || bare(fs::path(name).extension().string()) == "dll";
}
} // namespace

std::vector<fs::path> shared_with_links(const Graph& graph, const std::vector<std::string>& roots) {
  std::vector<fs::path> out;
  std::set<std::string> seen;
  std::vector<std::string> open = roots;
  while (!open.empty()) {
    const ResolvedPackage* package = graph.find(open.back());
    open.pop_back();
    if (package == nullptr || !seen.insert(package->name).second) continue;
    open.insert(open.end(), package->deps.begin(), package->deps.end());
    for (const fs::path& library : package->shared) add_with_links(out, library);
  }
  std::ranges::sort(out);
  return out;
}

InstallDependency install_dependency(const UnbuiltLink& library) {
  InstallDependency out;
  out.label = library.name;
  out.targets = {machine_target(library.name)};
  out.kind = !library.folder.empty() ? "prebuilt"
             : !library.finds.empty() ? "package"
             : !library.modules.empty() ? "modules" : "libraries";
  out.finds = library.finds;
  out.components = library.components;
  out.modules = library.modules;
  if (out.kind == "libraries") out.libraries = library.libraries;
  return out;
}

InstallDependency install_dependency(const ResolvedPackage& package) {
  InstallDependency out;
  out.label = package.label;
  out.targets = package.link_targets;
  if (is_mud_library(package)) {
    out.config = "find_dependency(" + cmake_quoted(package.name) + ")\n";
    out.modules = {package.name};
    return out;
  }
  out.modules = modules_of(package);
  if (out.modules.empty()) out.libraries = libraries_of(package.prefix);
  // Its CMake package is mud's own: nobody else has it, or one of another making.
  const bool generated = package.meta.generated.has_value();
  if (generated || package.settings.build == "sources") {
    out.config = find_by_hand(generated ? "" : package.name, package.label, out.targets,
                              out.modules, header_of(package), out.libraries);
    return out;
  }
  const std::set<std::string> linked(out.targets.begin(), out.targets.end());
  for (const ExportedPackage& exported : package.meta.packages) {
    std::set<std::string> components;
    bool owns = false;
    for (const ExportedTarget& target : exported.targets) {
      if (!linked.contains(target.name)) continue;
      owns = true;
      if (!target.component.empty()) components.insert(target.component);
    }
    if (!owns) continue;
    out.config += "find_dependency(" + cmake_quoted(exported.find);
    if (!components.empty()) out.config += " COMPONENTS";
    for (const std::string& component : components) out.config += " " + cmake_quoted(component);
    out.config += ")\n";
  }
  return out;
}

namespace {
std::vector<std::string> files_of(const Package& package, const fs::path& folder) {
  std::set<std::string> linked;
  if (package.library) {
    for (const std::string& include : package.library->public_includes) {
      linked.insert(include.substr(0, include.find('/')));
    }
  }
  return list_files(folder, linked);
}

// What `files` puts beside each program.
std::vector<InstallBeside> installed_beside(const Package& package, const fs::path& folder) {
  std::vector<InstallBeside> out;
  for (const Target& program : package.executables) {
    for (const BesideFile& one : files_beside(program, folder)) {
      const std::string inside = fs::path(one.place).parent_path().generic_string();
      out.push_back({{one.source, inside.empty() ? "bin" : "bin/" + inside}, program.cmake_name});
    }
  }
  return out;
}
} // namespace

InstallData install_data(const Package& package, const fs::path& folder, const Graph& graph,
                         const Workspace* workspace, const Member* member,
                         const std::vector<Package>& members, ProfileName profile) {
  InstallData data;
  const std::vector<std::string> files = files_of(package, folder);
  data.headers = installed_headers(package, files);
  data.licences = installed_licences(package, files);
  data.beside = installed_beside(package, folder);
  data.own_shared = is_shared(package);
  if (data.own_shared) data.own_shared_targets.push_back(package.library->cmake_name);
  std::vector<std::string> roots;
  for (const Dependency& dep : package.manifest.dependencies) roots.push_back(dep.name);
  std::vector<std::string> loaded; // what the members it uses need of the store
  if (member != nullptr) {
    roots.clear();
    for (const Dependency& dep : member->manifest.dependencies) roots.push_back(dep.name);
    const std::set<std::string> used = used_by(*workspace, member->manifest.name);
    for (std::size_t i = 0; i < members.size(); ++i) {
      const std::string& name = workspace->members[i].manifest.name;
      if (!used.contains(name)) continue;
      if (is_shared(members[i])) {
        data.own_shared = true;
        data.own_shared_targets.push_back(members[i].library->cmake_name);
      }
      for (const Dependency& dep : workspace->members[i].manifest.dependencies) {
        loaded.push_back(dep.name);
      }
      if (std::ranges::find(member->uses, name) == member->uses.end()) continue;
      const std::string& version = workspace->members[i].manifest.version;
      data.dependencies.push_back({name + " " + version, {name + "::" + name},
                                   "find_dependency(" + cmake_quoted(name) + ")\n",
                                   {name + (profile == ProfileName::dev ? "d" : "")}, {}});
    }
  }
  std::set<std::string> direct;
  for (const std::string& name : roots) {
    if (const ResolvedPackage* dep = graph.find(name); dep != nullptr && !dep->in_tree) {
      data.dependencies.push_back(install_dependency(*dep));
      direct.insert(dep->link_targets.begin(), dep->link_targets.end());
    }
  }
  for (const std::string& target : link_plan(graph, roots, {}).targets) {
    if (!direct.contains(target)) data.other_targets.push_back(target);
  }
  loaded.insert(loaded.end(), roots.begin(), roots.end());
  data.shared = shared_with_links(graph, loaded);
  std::set<std::string> own = linked_unbuilt(member != nullptr ? member->manifest : package.manifest);
  std::set<std::string> below;
  if (member != nullptr) {
    for (const std::string& name : used_by(*workspace, member->manifest.name)) {
      below.merge(linked_unbuilt(workspace->find(name)->manifest));
    }
  }
  for (const UnbuiltLink& library : graph.unbuilt) {
    const bool direct_one = own.contains(library.name);
    if (direct_one) data.dependencies.push_back(install_dependency(library));
    if (library.folder.empty() || !(direct_one || below.contains(library.name))) continue;
    for (const std::string& file : library.files) {
      if (is_shared_file(file)) add_with_links(data.shared, library.folder / fs::path(file));
    }
  }
  std::ranges::sort(data.shared);
  data.shared.erase(std::ranges::unique(data.shared).begin(), data.shared.end());
  return data;
}

std::string install_inputs(const Package& package, const fs::path& folder) {
  std::string out = "install\n";
  const std::vector<std::string> files = files_of(package, folder);
  for (const auto& list : {installed_headers(package, files), installed_licences(package, files)}) {
    for (const InstallFile& one : list) out += one.file + '\n';
  }
  for (const InstallBeside& one : installed_beside(package, folder)) {
    out += one.program + ' ' + one.file.file + '\n';
  }
  return out;
}

Result<void> install(const BuildOptions& options, const fs::path& prefix) {
  FileLock lock; // held until the files are out of the build folder
  auto built = build(options, &lock);
  if (!built) {
    return std::unexpected(built.error());
  }
  auto tools = ensure_tools();
  if (!tools) {
    return std::unexpected(tools.error());
  }
  const fs::path& build_dir = built->build_dir;
  const std::string name = built->package.manifest.name;
  std::vector<Part> parts = {{name, build_dir, ""}};
  std::set<std::string> unbuilt = linked_unbuilt(built->package.manifest);
  if (const auto text = read_file(options.project_root / names::manifest)) {
    if (const auto own = parse_workspace(*text, names::manifest); own && *own) {
      auto workspace = load_workspace(options.project_root, {}, to_string(options.profile));
      if (!workspace) return std::unexpected(workspace.error());
      auto members = load_members(*workspace);
      if (!members) return std::unexpected(members.error());
      parts = parts_of(*workspace, *members, options.members, build_dir);
      unbuilt.clear();
      for (const Part& part : parts) {
        std::set<std::string> all = used_by(*workspace, part.name);
        all.insert(part.name);
        for (const std::string& one : all) {
          unbuilt.merge(linked_unbuilt(workspace->find(one)->manifest));
        }
      }
    }
  }
  const fs::path manifest = build_dir / "install_manifest.txt";
  const fs::path script = build_dir / "mud-install.cmake";
  if (auto written = write_file(script, script_text(parts, manifest)); !written) {
    return std::unexpected(written.error());
  }
  const std::string destdir = get_env("DESTDIR").value_or("");
  // CMake puts what is below `C:/` into DESTDIR without the drive, and lists it so.
  const fs::path below = destdir.empty() ? prefix : (fs::path("/") / prefix.relative_path()).make_preferred();
  const std::string place = (destdir.empty() ? "" : "$DESTDIR") + below.string();
  Command command;
  command.program = tools->cmake;
  command.args = {"-DCMAKE_INSTALL_PREFIX=" + prefix.generic_string(), "-P", script.generic_string()};
  // Not by the times: two files that one checkout made have the same, and a rule of the project's
  // that puts one in the place of the other would do nothing.
  command.env["CMAKE_INSTALL_ALWAYS"] = "1";
  detail(display(command));
  auto ran = capture(command);
  if (!ran) return std::unexpected(ran.error());
  if (ran->exit_code != 0) {
    print_tool_output(*ran);
    const std::string said = ran->out + ran->err;
    const bool refused = said.find("ermission denied") != std::string::npos ||
                         said.find("administrative") != std::string::npos; // CMake breaks the line after it
    return fail("installing to " + ticked(place) + " failed",
                refused ? "choose a folder you can write to, or set DESTDIR to one: the files then go "
                          "below it, for you to copy as an administrator"
                        : "");
  }
  std::vector<std::string> files;
  for (const std::string& file : lines_of(manifest)) {
    const std::string inside = fs::path(file).lexically_normal().lexically_relative(below).generic_string();
    files.push_back(inside.empty() || inside.starts_with("..") ? file : inside);
  }
  if (files.empty()) {
    return fail(is_wrapped(built->package)
                    ? "the CMake files of " + ticked(name) + " install nothing"
                    : ticked(name) + " has nothing to install: it has no program and no library",
                is_wrapped(built->package)
                    ? "add install() commands to them, or turn on the option they are behind"
                    : "add src/main.cpp or a library, or install() commands in " +
                          std::string(names::default_script));
  }
  std::vector<fs::path> there; // the same, where they are on the disk
  for (const std::string& file : lines_of(manifest)) {
    there.push_back(destdir.empty() ? fs::path(file) : fs::path(destdir) / fs::path(file).relative_path());
  }
  const fs::path root = destdir.empty() ? prefix : fs::path(destdir) / prefix.relative_path();
  std::string names_of_parts;
  for (const Part& part : parts) names_of_parts += part.name + '|';
  if (auto done = remove_left_over(build_dir / "mud-installed", root, names_of_parts, there); !done) {
    return std::unexpected(done.error());
  }
  std::set<std::string> copies;
  for (const Part& part : parts) {
    for (std::string& file : lines_of(part.dir / "mud-install" / "copies.txt")) {
      copies.insert(std::move(file));
    }
  }
  std::string chosen;
  for (const std::string& member : options.members) {
    chosen += (chosen.empty() ? "" : ", ") + ticked(member);
  }
  status("Installing", (chosen.empty() ? ticked(name) : chosen) + " in " + place);
  say_installed(files, copies);
  say_left(build_dir, unbuilt);
  for (const Part& part : parts) {
    for (const std::string& line : lines_of(part.dir / "mud-install" / "warnings.txt")) {
      warning(line);
    }
  }
  // Its rules keep no run path to the store, and mud adds none to them.
  if (is_wrapped(built->package)) {
    for (const fs::path& entry : recorded_prefixes(options.project_root, options.profile)
                                     .value_or(std::vector<fs::path>())) {
      const auto shared = find_shared_libraries(entry);
      if (!shared || shared->empty()) continue;
      const auto meta = read_file(entry / names::entry_meta);
      const auto parsed = meta ? parse_meta(*meta) : std::unexpected(meta.error());
      warning("the shared library " + ticked(shared->front()) + " of " +
              (parsed ? parsed->name : entry.filename().string()) +
              " is not installed: the project's own CMake files have to do that, with "
              "install(IMPORTED_RUNTIME_ARTIFACTS)");
    }
  }
  return {};
}

} // namespace mud
