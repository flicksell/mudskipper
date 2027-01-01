#include "driver/beside.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <system_error>
#include <tuple>
#include <utility>

#include "driver/wrapped.hpp"
#include "nlohmann/json.hpp"
#include "util/fs.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;

// What mud has copied: for each place, the file it is from as that was then.
struct Copied {
  std::string from;
  std::uintmax_t size = 0;
  std::int64_t time = 0;
  bool operator==(const Copied&) const = default;
};
using Record = std::map<std::string, Copied>;

Record read_record(const fs::path& file) {
  Record record;
  const nlohmann::json json = nlohmann::json::parse(read_file(file).value_or(""), nullptr, false);
  if (!json.is_object()) return record;
  for (const auto& [place, one] : json.items()) {
    if (!one.is_array() || one.size() != 3 || !one[0].is_string() || !one[1].is_number_unsigned() ||
        !one[2].is_number_integer()) {
      continue;
    }
    record[place] = {one[0].get<std::string>(), one[1].get<std::uintmax_t>(),
                     one[2].get<std::int64_t>()};
  }
  return record;
}

std::string record_text(const Record& record) {
  nlohmann::json json = nlohmann::json::object();
  for (const auto& [place, one] : record) json[place] = {one.from, one.size, one.time};
  // A name on Linux may be no UTF-8: its file is then copied each time.
  return json.dump(1, ' ', false, nlohmann::json::error_handler_t::replace) + "\n";
}

// A folder that programs find files in, and, for a bundle of macOS, the one of its program, which then
// has links: nothing but programs may lie beside that one in a bundle that is to be signed.
struct Place {
  fs::path files;
  fs::path links = {};
  auto operator<=>(const Place&) const = default;
};

Place place_of_program(const fs::path& program) {
  const fs::path beside = program.parent_path();
  const fs::path contents = beside.parent_path();
  if (beside.filename() == "MacOS" && contents.filename() == "Contents" &&
      contents.parent_path().extension() == ".app") {
    return {contents / "Resources", beside};
  }
  return {beside};
}

std::unexpected<Error> cannot_copy(const fs::path& from, const fs::path& to,
                                   const std::error_code& error) {
  return fail("cannot copy " + from.string() + " to " + to.string() + ": " + os_message(error),
              "a program that uses it may still be running");
}

Result<void> place_copy(const fs::path& from, const fs::path& to) {
  std::error_code error;
  std::error_code ignored;
  fs::create_directories(to.parent_path(), error);
  if (!error) fs::remove(to, error);
  if (!error) copy_one_file(from, to, error);
  if (!error) { // the project's may be read-only, and this one is replaced by the next
    fs::permissions(to, fs::perms::owner_write, fs::perm_options::add, error);
  }
  if (error) return cannot_copy(from, to, error);
  fs::last_write_time(to, fs::last_write_time(from, ignored), ignored);
  return {};
}

Result<void> place_link(const std::string& target, const fs::path& at) {
  std::error_code error;
  fs::create_directories(at.parent_path(), error);
  if (!error) fs::remove_all(at, error);
  if (!error) fs::create_directory_symlink(target, at, error);
  if (error) return cannot_copy(target, at, error);
  return {};
}

// Takes away what was copied to `place` of `build_dir`, and the folders that are empty then.
void take_away(const std::string& place, const fs::path& build_dir) {
  std::error_code error;
  fs::remove(build_dir / place, error);
  if (place.starts_with("..")) return; // where build.cmake has put the program
  for (fs::path folder = (build_dir / place).parent_path();
       !error && folder != build_dir && fs::is_empty(folder, error) && !error;
       folder = folder.parent_path()) {
    fs::remove(folder, error);
  }
}

} // namespace

std::vector<BesideFile> files_beside(const Target& program, const fs::path& folder) {
  std::vector<BesideFile> out;
  for (const std::string& named : program.files) {
    const fs::path path = folder / named;
    const std::string name = path.filename().string();
    std::error_code error;
    if (!fs::is_directory(path, error)) {
      out.push_back({path, named, name});
      continue;
    }
    for (const std::string& file : list_files(path, {""})) {
      out.push_back({path / file, named + "/" + file, name + "/" + file});
    }
  }
  return out;
}

Result<void> place_files(const std::vector<PackageFolder>& packages, const fs::path& build_dir) {
  const fs::path record_file = build_dir / "mud-files.json";
  const bool any = std::ranges::any_of(packages, [](const PackageFolder& one) {
    return std::ranges::any_of(one.package->executables,
                               [](const Target& program) { return !program.files.empty(); });
  });
  std::error_code error;
  if (!any && !fs::exists(record_file, error)) return {};

  std::map<std::string, fs::path> programs; // where CMake has each
  if (any) {
    auto all = wrapped::executables(build_dir);
    if (!all) return std::unexpected(all.error());
    for (wrapped::Executable& one : *all) programs[one.name] = std::move(one.file);
  }
  Record now;
  std::map<std::string, fs::path> sources; // of the files among them
  for (const auto& [package, folder] : packages) {
    for (const Target& program : package->executables) {
      const auto file = programs.find(program.cmake_name);
      if (program.files.empty() || file == programs.end()) continue;
      // A test has them beside itself as well, also where the program is in a bundle.
      std::set<Place> places = {place_of_program(file->second)};
      if (!package->tests.empty()) places.insert(Place{build_dir / "bin"});
      const std::vector<BesideFile> files = files_beside(program, folder);
      for (const Place& place : places) {
        for (const BesideFile& one : files) {
          Copied copied{one.from.generic_string(), fs::file_size(one.from, error), 0};
          if (!error) copied.time = fs::last_write_time(one.from, error).time_since_epoch().count();
          if (error) return cannot_copy(one.from, place.files / one.place, error);
          const std::string key = generic_relative(place.files / one.place, build_dir);
          sources[key] = one.from;
          now[key] = std::move(copied);
        }
        if (place.links.empty()) continue;
        for (const std::string& named : program.files) {
          const std::string name = fs::path(named).filename().string();
          now[generic_relative(place.links / name, build_dir)] = {"../Resources/" + name};
        }
      }
    }
  }
  // First what is gone: a file whose name has changed in case alone is one place on macOS and Windows.
  const Record before = read_record(record_file);
  for (const auto& [place, copied] : before) {
    if (!now.contains(place)) take_away(place, build_dir);
  }
  for (const auto& [place, copied] : now) {
    const fs::path to = build_dir / place;
    const auto last = before.find(place);
    if (last != before.end() && last->second == copied && fs::exists(to, error)) continue;
    const auto source = sources.find(place);
    auto made = source == sources.end() ? place_link(copied.from, to)
                                          : place_copy(source->second, to);
    if (!made) return made;
  }
  if (now == before) return {};
  return write_file(record_file, record_text(now));
}

} // namespace mud
