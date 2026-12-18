// What wrapped mode reads besides the manifest. Rules: docs/contracts/wrapped.md.
#include "driver/wrapped.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <system_error>
#include <utility>

#include "deps/plan.hpp"
#include "nlohmann/json.hpp"
#include "spec/spec.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud::wrapped {
namespace {

namespace fs = std::filesystem;

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
bool is_name_start(char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '_'; }
bool is_name_char(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

struct Command {
  std::string name; // lower case
  std::vector<std::string> args;
};

// Reads CMake's language just far enough to list its commands and their arguments.
class Reader {
public:
  explicit Reader(std::string_view text) : text_(text) {}

  // The next command, or nothing at the end of the text.
  std::optional<Command> next() {
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      if (is_space(c)) {
        ++pos_;
      } else if (c == '#') {
        skip_comment();
      } else if (is_name_start(c)) {
        const std::size_t start = pos_;
        while (pos_ < text_.size() && is_name_char(text_[pos_])) ++pos_;
        Command command{lower(text_.substr(start, pos_ - start)), {}};
        while (pos_ < text_.size() && (text_[pos_] == ' ' || text_[pos_] == '\t')) ++pos_;
        if (pos_ < text_.size() && text_[pos_] == '(') {
          ++pos_;
          read_arguments(command.args);
          return command;
        }
      } else {
        ++pos_;
      }
    }
    return std::nullopt;
  }

private:
  // At `[`: the length of a bracket opening `[==[`, or 0 when it is none.
  std::size_t bracket_open(std::size_t at, std::size_t& equals) const {
    std::size_t i = at + 1;
    while (i < text_.size() && text_[i] == '=') ++i;
    if (i < text_.size() && text_[i] == '[') {
      equals = i - at - 1;
      return i - at + 1;
    }
    return 0;
  }

  // Past the matching `]==]`; returns the text inside.
  std::string read_bracket(std::size_t open_length, std::size_t equals) {
    const std::string close = "]" + std::string(equals, '=') + "]";
    const std::size_t start = pos_ + open_length;
    const std::size_t end = text_.find(close, start);
    const std::size_t stop = end == std::string_view::npos ? text_.size() : end;
    pos_ = end == std::string_view::npos ? text_.size() : end + close.size();
    return std::string(text_.substr(start, stop - start));
  }

  void skip_comment() {
    std::size_t equals = 0;
    if (pos_ + 1 < text_.size() && text_[pos_ + 1] == '[') {
      ++pos_;
      if (const std::size_t open = bracket_open(pos_, equals)) {
        read_bracket(open, equals);
        return;
      }
    }
    while (pos_ < text_.size() && text_[pos_] != '\n') ++pos_;
  }

  void read_arguments(std::vector<std::string>& args) {
    int depth = 0;
    while (pos_ < text_.size()) {
      const char c = text_[pos_];
      std::size_t equals = 0;
      if (is_space(c)) {
        ++pos_;
      } else if (c == '#') {
        skip_comment();
      } else if (c == '(') {
        ++depth;
        ++pos_;
      } else if (c == ')') {
        ++pos_;
        if (depth-- == 0) return;
      } else if (c == '"') {
        std::string value;
        ++pos_;
        while (pos_ < text_.size() && text_[pos_] != '"') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) ++pos_;
          value += text_[pos_++];
        }
        ++pos_;
        args.push_back(std::move(value));
      } else if (c == '[' && bracket_open(pos_, equals)) {
        args.push_back(read_bracket(bracket_open(pos_, equals), equals));
      } else {
        std::string value;
        while (pos_ < text_.size() && !is_space(text_[pos_]) && text_[pos_] != '(' &&
               text_[pos_] != ')' && text_[pos_] != '"' && text_[pos_] != '#') {
          if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) value += text_[pos_++];
          value += text_[pos_++];
        }
        args.push_back(std::move(value));
      }
    }
  }

  std::string_view text_;
  std::size_t pos_ = 0;
};

std::vector<long> numbers(std::string_view version) {
  std::vector<long> parts;
  long value = 0;
  bool digits = false;
  for (const char c : version) {
    if (c >= '0' && c <= '9') {
      value = value * 10 + (c - '0');
      digits = true;
    } else if (c == '.' && digits) {
      parts.push_back(value);
      value = 0;
      digits = false;
    } else {
      break;
    }
  }
  if (digits) parts.push_back(value);
  return parts;
}

} // namespace

Scan scan(std::string_view cmakelists) {
  Scan result;
  Reader reader(cmakelists);
  int depth = 0;      // if, foreach and while blocks
  int definition = 0; // function and macro bodies, which run only when called
  while (const auto command = reader.next()) {
    const std::string& name = command->name;
    if (name == "function" || name == "macro") {
      ++definition;
      continue;
    }
    if (name == "endfunction" || name == "endmacro") {
      definition = std::max(0, definition - 1);
      continue;
    }
    if (definition > 0) continue;
    if (name == "if" || name == "foreach" || name == "while" || name == "block") {
      ++depth;
    } else if (name == "endif" || name == "endforeach" || name == "endwhile" ||
               name == "endblock") {
      depth = std::max(0, depth - 1);
    } else if (name == "project") {
      if (!result.has_project && !command->args.empty()) {
        result.project_name = command->args.front();
      }
      result.has_project = true;
    } else if (depth > 0) {
      continue;
    } else if (name == "cmake_minimum_required" && !result.min_version) {
      const auto& args = command->args;
      const auto version = std::find(args.begin(), args.end(), "VERSION");
      if (version != args.end() && version + 1 != args.end()) {
        const std::string range = *(version + 1);
        result.min_version = range.substr(0, range.find("..."));
      }
    } else if (name == "set" && !result.has_project && !command->args.empty()) {
      const std::string& variable = command->args.front();
      if (variable == "CMAKE_TOOLCHAIN_FILE" || variable == "CMAKE_C_COMPILER" ||
          variable == "CMAKE_CXX_COMPILER") {
        result.set_before_project.push_back(variable);
      }
    }
  }
  return result;
}

bool newer(std::string_view a, std::string_view b) {
  std::vector<long> left = numbers(a);
  std::vector<long> right = numbers(b);
  const std::size_t size = std::max(left.size(), right.size());
  left.resize(size, 0);
  right.resize(size, 0);
  return left > right;
}

Result<void> check(std::string_view cmakelists, std::string_view file,
                   std::string_view cmake_version) {
  const Scan found = scan(cmakelists);
  const std::string name = "`" + std::string(file) + "`";
  if (!found.has_project) {
    return fail(name + " has no project() call",
                "mud adds its targets after the first project() call of the top-level "
                "CMakeLists.txt: call project() there",
                exit_usage);
  }
  if (!found.set_before_project.empty()) {
    const std::string& variable = found.set_before_project.front();
    if (variable == "CMAKE_TOOLCHAIN_FILE") {
      return fail(name + " sets CMAKE_TOOLCHAIN_FILE before project(), which would replace "
                         "mud's toolchain file",
                  "remove the line that sets CMAKE_TOOLCHAIN_FILE, or guard it with "
                  "`if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)`: mud's toolchain file chooses the "
                  "compiler and where packages are found",
                  exit_usage);
    }
    return fail(name + " sets " + variable + " before project(), which would replace mud's compiler",
                "remove the line: mud chooses the compiler, and the CC and CXX environment "
                "variables choose another",
                exit_usage);
  }
  if (found.min_version && newer(*found.min_version, cmake_version)) {
    return fail(name + " requires CMake " + *found.min_version + " or newer, and mud's CMake is " +
                    std::string(cmake_version),
                "set MUD_CMAKE to a newer cmake");
  }
  return {};
}

fs::path query_file(const fs::path& build_dir) {
  return build_dir / ".cmake" / "api" / "v1" / "query" / "client-mud" / "codemodel-v2";
}

namespace {

fs::path reply_dir(const fs::path& build_dir) {
  return build_dir / ".cmake" / "api" / "v1" / "reply";
}

// The latest index file's reply to our query: the codemodel file, or empty.
fs::path codemodel_file(const fs::path& build_dir) {
  std::error_code error;
  fs::path latest;
  for (fs::directory_iterator it(reply_dir(build_dir), error), end; !error && it != end;
       it.increment(error)) {
    const std::string name = it->path().filename().string();
    if (name.starts_with("index-") && name.ends_with(".json") &&
        (latest.empty() || name > latest.filename().string())) {
      latest = it->path();
    }
  }
  if (latest.empty()) return {};
  const auto text = read_file(latest);
  if (!text) return {};
  const nlohmann::json index = nlohmann::json::parse(*text, nullptr, false);
  if (!index.is_object()) return {};
  const auto reply = index.find("reply");
  if (reply == index.end() || !reply->is_object()) return {};
  const auto client = reply->find("client-mud");
  if (client == reply->end() || !client->is_object()) return {};
  const auto codemodel = client->find("codemodel-v2");
  if (codemodel == client->end() || !codemodel->is_object()) return {};
  const auto file = codemodel->find("jsonFile");
  if (file == codemodel->end() || !file->is_string()) return {};
  return reply_dir(build_dir) / file->get<std::string>();
}

Result<nlohmann::json> read_json(const fs::path& path) {
  auto text = read_file(path);
  if (!text) return std::unexpected(text.error());
  nlohmann::json json = nlohmann::json::parse(*text, nullptr, false);
  if (!json.is_object()) return fail("cannot read CMake's File API reply " + path.string());
  return json;
}

std::string string_at(const nlohmann::json& json, const char* key) {
  const auto found = json.find(key);
  return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
}

} // namespace

bool has_reply(const fs::path& build_dir) {
  std::error_code error;
  const fs::path file = codemodel_file(build_dir);
  return !file.empty() && fs::is_regular_file(file, error);
}

Result<std::vector<Executable>> executables(const fs::path& build_dir) {
  const fs::path file = codemodel_file(build_dir);
  if (file.empty()) return fail("CMake wrote no File API reply in " + build_dir.string());
  auto codemodel = read_json(file);
  if (!codemodel) return std::unexpected(codemodel.error());
  std::vector<Executable> found;
  const auto configurations = codemodel->find("configurations");
  if (configurations == codemodel->end() || !configurations->is_array() ||
      configurations->empty()) {
    return found;
  }
  // One configuration: the build directory is a single-configuration Ninja one.
  const auto targets = configurations->front().find("targets");
  if (targets == configurations->front().end() || !targets->is_array()) return found;
  for (const auto& entry : *targets) {
    if (!entry.is_object()) continue;
    auto target = read_json(reply_dir(build_dir) / string_at(entry, "jsonFile"));
    if (!target) return std::unexpected(target.error());
    if (string_at(*target, "type") != "EXECUTABLE") continue;
    const std::string on_disk = string_at(*target, "nameOnDisk");
    const auto artifacts = target->find("artifacts");
    if (artifacts == target->end() || !artifacts->is_array()) continue;
    // The program itself; on Windows a .pdb is listed beside it.
    for (const auto& artifact : *artifacts) {
      const fs::path path(string_at(artifact, "path"));
      if (path.empty() || (!on_disk.empty() && path.filename() != on_disk)) continue;
      found.push_back({string_at(*target, "name"),
                       (path.is_absolute() ? path : build_dir / path).lexically_normal()});
      break;
    }
  }
  std::sort(found.begin(), found.end(),
            [](const Executable& a, const Executable& b) { return a.name < b.name; });
  return found;
}

Result<std::vector<Test>> parse_tests(std::string_view ctest_json) {
  const nlohmann::json json = nlohmann::json::parse(ctest_json, nullptr, false);
  if (!json.is_object()) return fail("cannot read the list of tests from CTest");
  std::vector<Test> tests;
  const auto list = json.find("tests");
  if (list == json.end() || !list->is_array()) return tests;
  for (const auto& entry : *list) {
    if (!entry.is_object()) continue;
    Test test{string_at(entry, "name"), {}};
    const auto command = entry.find("command");
    if (command != entry.end() && command->is_array() && !command->empty() &&
        command->front().is_string()) {
      test.command = command->front().get<std::string>();
    }
    tests.push_back(std::move(test));
  }
  return tests;
}

namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

std::string dep_name_hint(std::string_view cmake_name) {
  std::string lowered = lower(cmake_name);
  return is_package_name(lowered) ? lowered : "<name>";
}

bool looks_like_archive_url(std::string_view url) {
  const std::string lowered = lower(url);
  const std::string_view path = std::string_view(lowered).substr(0, lowered.find_first_of("?#"));
  for (const std::string_view ext :
       {".tar.gz", ".tgz", ".tar.xz", ".txz", ".tar.bz2", ".tbz2", ".tar.zst", ".zip"}) {
    if (path.ends_with(ext)) return true;
  }
  return false;
}

} // namespace

std::optional<Error> diagnose_configure_failure(std::string_view project_name,
                                                const std::vector<Request>& requests,
                                                const NameMap& map,
                                                std::string_view os_release) {
  const Request* failed = nullptr;
  for (auto it = requests.rbegin(); it != requests.rend(); ++it) {
    if (it->required && !it->found) {
      failed = &*it;
      break;
    }
  }
  if (failed == nullptr) {
    return std::nullopt;
  }

  const std::string tool(names::tool);
  const std::string self = ticked(project_name);

  if (failed->answer == Request::Answer::system) {
    return Error{self + " requires " + ticked(failed->name) +
                     ", a system package that is not installed",
                 deps::system_install_help(failed->name, os_release), exit_failure};
  }
  if (failed->answer == Request::Answer::tool) {
    return std::nullopt;
  }

  const std::optional<std::string> mapped =
      (failed->kind == Request::Kind::fetch_content && !failed->url.empty())
          ? map.package_for_url(failed->url)
          : map.package_for_find(failed->name);

  if (failed->answer == Request::Answer::store_rejected) {
    std::string what = ticked(failed->name);
    if (!failed->version.empty()) {
      what += " version " + failed->version;
    }
    for (std::size_t i = 0; i < failed->components.size(); ++i) {
      what += (i == 0 ? " with components " : ", ") + failed->components[i];
    }
    const std::string copy =
        mapped ? "the built " + ticked(*mapped) : "the store's copy";
    return Error{self + " requires " + what + ", which " + copy + " does not satisfy",
                 "mud builds one version of each package; check the version or components required",
                 exit_failure};
  }

  if (failed->answer != Request::Answer::not_found) {
    return std::nullopt;
  }

  if (failed->kind == Request::Kind::fetch_content) {
    const std::string from = failed->url.empty() ? "" : " from " + failed->url;
    if (mapped) {
      const std::string suffix = lower(failed->name) == lower(*mapped)
                                     ? ", which is in the index"
                                     : ", which is in the index as " + ticked(*mapped);
      return Error{self + " fetches " + ticked(failed->name) + from + suffix,
                   "add it with: " + tool + " add " + *mapped, exit_failure};
    }
    const std::string dep = dep_name_hint(failed->name);
    const std::string source_flag =
        failed->url.empty()
            ? "--git <url>"
            : (looks_like_archive_url(failed->url) ? "--url " : "--git ") + failed->url;
    return Error{self + " fetches " + ticked(failed->name) + from +
                     ", which is neither a dependency nor in the index",
                 "add it with: " + tool + " add " + dep + " " + source_flag, exit_failure};
  }

  if (mapped) {
    const std::string suffix = lower(failed->name) == lower(*mapped)
                                   ? ", which is in the index"
                                   : ", which is in the index as " + ticked(*mapped);
    return Error{self + " requires the CMake package " + ticked(failed->name) + suffix,
                 "add it with: " + tool + " add " + *mapped, exit_failure};
  }
  return Error{self + " requires the CMake package " + ticked(failed->name) +
                   ", which is neither a dependency nor in the index",
               "add it with: " + tool + " add " + dep_name_hint(failed->name) + " --git <url>",
               exit_failure};
}

} // namespace mud::wrapped
