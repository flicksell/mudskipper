#include "driver/blame.hpp"

#include <algorithm>
#include <iterator>
#include <map>
#include <system_error>
#include <utility>

#include "driver/driver.hpp"
#include "spec/spec.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/signs.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// The library files of an entry, by name.
std::vector<std::string> library_files(const fs::path& prefix) {
  std::vector<std::string> names;
  std::error_code error;
  for (fs::directory_iterator it(prefix / "lib", error), end; !error && it != end;
       it.increment(error)) {
    const std::string extension = it->path().extension().string();
    if (extension == ".a" || extension == ".lib") names.push_back(it->path().filename().string());
  }
  return names;
}

// Whether the entry has the header `name` ("SDL_mixer.h", "openssl/ssl.h") in some folder of its
// include/.
bool installs_header(const fs::path& prefix, const std::string& name) {
  const fs::path wanted = fs::path(name).lexically_normal();
  std::error_code error;
  for (fs::recursive_directory_iterator it(prefix / "include", error), end; !error && it != end;
       it.increment(error)) {
    if (it->path().filename() == wanted.filename() &&
        ("/" + it->path().generic_string()).ends_with("/" + wanted.generic_string())) {
      return true;
    }
  }
  return false;
}

// A file's name in `text`, not as the end or the start of a longer one.
bool names_file(std::string_view text, std::string_view name) {
  return has_word(text, name, "_-.+");
}

// The library file of `files` whose shared form `missing`, a library the linker did not find, is:
// Visual C++'s names have it that boost_x.lib is the DLL's and libboost_x.lib the static library.
std::string static_form(const std::vector<std::string>& files,
                        const std::vector<MissingFile>& missing) {
  for (const MissingFile& file : missing) {
    const auto found = std::ranges::find(files, "lib" + file.name + ".lib");
    if (file.library && found != files.end()) return *found;
  }
  return {};
}

// What the output says went wrong, less its warnings and the commands it shows: those name every
// dependency. From the first error of CMake's or a tool's on.
std::string complaints(std::string_view output) {
  std::string text;
  bool begun = false;
  for (const std::string_view line : lines_of(output)) {
    begun = begun || line.find("rror") != std::string_view::npos ||
            line.starts_with(signs::step_failed) || signs::says(line, signs::undefined_symbol);
    if (begun && line.find(": warning") == std::string_view::npos &&
        line.find(" -o ") == std::string_view::npos &&
        line.find(" /Fo") == std::string_view::npos && line.find(" /out:") == std::string_view::npos) {
      text.append(line).append("\n");
    }
  }
  std::ranges::replace(text, '\\', '/'); // the paths of Windows' tools
  return text;
}

bool points_at(const StorePackage& package, const std::string& text,
               const std::vector<MissingFile>& missing) {
  if (text.find("/" + package.prefix.filename().generic_string() + "/") != std::string::npos) {
    return true;
  }
  const std::vector<std::string> files = library_files(package.prefix);
  return std::ranges::any_of(files,
                             [&](const std::string& file) { return names_file(text, file); }) ||
         !static_form(files, missing).empty() ||
         std::ranges::any_of(missing, [&](const MissingFile& file) {
           return !file.library && installs_header(package.prefix, file.name);
         });
}

} // namespace

std::set<std::string> pointed_at(const std::set<std::string>& names, const Error& error,
                                 const Failure& failure) {
  std::set<std::string> out;
  for (const std::string& name : names) {
    if (error.message.find("`" + name + "`") != std::string::npos) out.insert(name);
  }
  if (!out.empty()) return out;
  const std::string text = complaints(failure.output);
  const std::vector<MissingFile> missing = missing_files(failure.output);
  std::map<std::string, const StorePackage*> packages;
  for (const StorePackage& package : failure.packages) packages[package.name] = &package;
  // The packages the output shows, and up from each to those of `names` that brought it.
  std::set<std::string> shown;
  for (const auto& [name, package] : packages) {
    if (points_at(*package, text, missing)) shown.insert(name);
  }
  for (const std::string& name : names) {
    if (shown.contains(name)) out.insert(name);
  }
  if (!out.empty()) return out;
  for (const std::string& name : names) {
    std::vector<std::string> open = {name};
    std::set<std::string> seen;
    while (!open.empty()) {
      const std::string next = std::move(open.back());
      open.pop_back();
      if (!seen.insert(next).second) continue;
      if (shown.contains(next)) out.insert(name);
      if (const auto known = packages.find(next); known != packages.end()) {
        open.insert(open.end(), known->second->deps.begin(), known->second->deps.end());
      }
    }
  }
  return out;
}

std::string wanted_shared(const StorePackage& package, std::string_view output) {
  const std::vector<std::string> files = library_files(package.prefix);
  std::string_view before; // CMake breaks a message after a path as long as the store's
  for (const std::string_view line : lines_of(output)) {
    const std::string_view above = std::exchange(before, line);
    if (line.find(" -o ") != std::string_view::npos ||
        line.find("shared") == std::string_view::npos || line.starts_with("-- ")) {
      continue;
    }
    for (const std::string& file : files) {
      if (names_file(line, file) ||
          (above.find(" -o ") == std::string_view::npos && names_file(above, file))) {
        return file;
      }
    }
  }
  return static_form(files, missing_files(output));
}

std::string way_back(const std::set<std::string>& dependencies,
                     const std::optional<std::set<std::string>>& built_with, const Error& error,
                     const Failure& failure, const std::map<std::string, std::string>& along) {
  std::set<std::string> added;
  std::ranges::set_difference(dependencies, built_with.value_or(std::set<std::string>()),
                              std::inserter(added, added.end()));
  if (added.empty()) return {};
  const auto undo = [](const std::string& name) {
    return "`" + std::string(names::tool) + " remove " + name + "` undoes the add";
  };
  // One that came along with another goes with it.
  const auto as_added = [&](const std::set<std::string>& names) {
    std::set<std::string> out;
    for (const std::string& name : names) {
      const auto with = along.find(name);
      out.insert(with != along.end() && added.contains(with->second) ? with->second : name);
    }
    return out;
  };
  const std::set<std::string> pointed = as_added(pointed_at(added, error, failure));
  const std::set<std::string> suspects = pointed.empty() ? as_added(added) : pointed;
  if (suspects.size() > 1) {
    std::string list;
    for (const std::string& name : suspects) list += (list.empty() ? "`" : ", `") + name + "`";
    return list + " come from mud, not from this machine; if one of them is the cause, " +
           undo("<name>");
  }
  const std::string& name = *suspects.begin();
  const auto package = std::ranges::find(failure.packages, name, &StorePackage::name);
  if (package != failure.packages.end() &&
      !wanted_shared(*package, complaints(failure.output)).empty()) {
    if (package->static_only) {
      return "this project needs `" + name + "` as a shared library, and " +
             std::string(names::tool) + " can build it only as a static one: " + undo(name);
    }
    return "this project needs `" + name + "` as a shared library: set `options = { " +
           std::string(shared_option) + " = true }` on it in " + std::string(names::manifest) +
           ", or " + undo(name);
  }
  if (built_with) {
    return "the last build that worked was without `" + name + "`: " + undo(name);
  }
  if (!pointed.empty()) {
    return "`" + name + "` from mud is the likely cause: " + undo(name);
  }
  return "`" + name + "` comes from mud, not from this machine; if that is the cause, " +
         undo(name);
}

} // namespace mud
