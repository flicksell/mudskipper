#include "driver/description.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <sstream>
#include <system_error>

#include "driver/wrapped.hpp"
#include "nlohmann/json.hpp"
#include "util/cmake_reader.hpp"
#include "util/fs.hpp"
#include "util/names.hpp"
#include "util/text.hpp"

namespace mud {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

std::string text_at(const json& object, const char* key) {
  const auto found = object.find(key);
  return found != object.end() && found->is_string() ? found->get<std::string>() : std::string();
}

const json& list_at(const json& object, const char* key) {
  static const json none = json::array();
  const auto found = object.find(key);
  return found != object.end() && found->is_array() ? *found : none;
}

std::optional<std::size_t> number_at(const json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number_unsigned()) return std::nullopt;
  return found->get<std::size_t>();
}

// A folder by both of its names, its links resolved and not: CMake uses either.
struct Folder {
  std::vector<std::string> names;

  explicit Folder(const fs::path& path) {
    std::error_code error;
    names.push_back(path.lexically_normal().generic_string());
    const fs::path real = fs::weakly_canonical(path, error);
    if (!error && real.generic_string() != names.front()) names.push_back(real.generic_string());
  }

  // `path` relative to the folder, "." for itself; nothing outside it.
  std::optional<std::string> relative(const std::string& path) const {
    for (const std::string& name : names) {
      if (path == name) return ".";
      if (path.size() > name.size() && path.starts_with(name) && path[name.size()] == '/') {
        return path.substr(name.size() + 1);
      }
    }
    return std::nullopt;
  }

  // The folder's names in `text` replaced by `by`.
  std::string without(std::string text, std::string_view by) const {
    for (const std::string& name : names) {
      for (std::size_t at = text.find(name); at != std::string::npos; at = text.find(name, at)) {
        text.replace(at, name.size(), by);
        at += by.size();
      }
    }
    return text;
  }
};

std::string file_name(std::string_view path) {
  return std::string(path.substr(path.find_last_of('/') + 1));
}

bool has_ending(std::string_view file, std::initializer_list<std::string_view> endings) {
  return std::ranges::any_of(endings, [&](std::string_view end) { return file.ends_with(end); });
}
bool is_header(std::string_view file) {
  return has_ending(file, {".h", ".hpp", ".hh", ".hxx", ".h++", ".inc", ".inl", ".ipp"});
}

// Whether a flag's value is the next word.
bool takes_word(const std::string& flag) {
  static const std::set<std::string_view> pairs = {
      "-arch", "-isysroot", "-Xclang", "-include", "-isystem", "-iquote", "-idirafter", "-I", "-D",
      "-U", "-x", "-target", "-framework", "-Xpreprocessor", "/FI", "-Xarch_arm64", "-Xarch_x86_64",
      "-imacros", "-L", "-F", "-install_name", "-compatibility_version", "-current_version"};
  return pairs.contains(flag);
}

// A flag of the compiler that means nothing when the same program links.
bool is_compile_only(std::string_view flag) {
  if (flag.starts_with("-std=")) return true;
  if (!flag.starts_with("-f")) return false;
  for (const std::string_view linked : {"-fsanitize", "-fno-sanitize", "-flto", "-fno-lto", "-fprofile", "-fopenmp", "-fuse-ld",
                                        "-fobjc-arc", "-fPI", "-fpi", "-fwhole-program", "-fsplit-stack", "-framework"}) {
    if (flag.starts_with(linked)) return false;
  }
  return true;
}

// What CMake makes for itself in a build folder.
bool is_cmakes_own(std::string_view relative) {
  return relative.starts_with("CMakeFiles/") || relative.find("/CMakeFiles/") != std::string::npos ||
         relative.starts_with("_deps/") || relative.find("/_deps/") != std::string::npos ||
         relative.find("_autogen/") != std::string::npos || relative.starts_with(".");
}

class Reader {
public:
  Reader(const fs::path& root, const fs::path& build_dir)
      : root_(root), build_(build_dir), reply_(build_dir / ".cmake" / "api" / "v1" / "reply") {
    out_.root = root;
    out_.build_dir = build_dir;
  }

  Result<BuildDescription> read() {
    const fs::path file = wrapped::codemodel_file(out_.build_dir);
    if (file.empty()) return fail("CMake wrote no File API reply in " + out_.build_dir.string());
    auto model = read_json(file);
    if (!model) return std::unexpected(model.error());
    if (const auto paths = model->find("paths"); paths != model->end()) {
      source_ = text_at(*paths, "source");
    }
    if (const auto version = model->find("version"); version != model->end()) {
      const std::size_t minor = number_at(*version, "minor").value_or(0);
      out_.has_links = minor >= 9;
      out_.has_interfaces = minor >= 12;
    }
    read_cache();
    const json& configurations = list_at(*model, "configurations");
    if (configurations.empty()) return std::move(out_);
    const json& configuration = configurations.front();
    read_subprojects(configuration);
    for (const json& entry : list_at(configuration, "abstractTargets")) {
      auto target = read_json(reply_ / text_at(entry, "jsonFile"));
      if (!target) return std::unexpected(target.error());
      if (target->value("imported", false)) {
        imported_[text_at(*target, "id")] = text_at(*target, "name");
        out_.imported.push_back({text_at(*target, "name"), place(*target, *target)});
      } else if (text_at(*target, "type") == "INTERFACE_LIBRARY") {
        read_target(*target);
      }
    }
    for (const json& entry : list_at(configuration, "targets")) {
      auto target = read_json(reply_ / text_at(entry, "jsonFile"));
      if (!target) return std::unexpected(target.error());
      read_target(*target);
    }
    for (BuildTarget& target : out_.targets) finish_links(target);
    std::ranges::sort(out_.targets, {}, &BuildTarget::name);
    read_headers();
    out_.tests = read_tests(out_.build_dir);
    for (BuildTest& test : out_.tests) finish_test(test);
    return std::move(out_);
  }

private:
  Result<json> read_json(const fs::path& file) {
    auto text = read_file(file);
    if (!text) return std::unexpected(text.error());
    json target = json::parse(*text, nullptr, false);
    if (!target.is_object()) return fail("cannot read CMake's File API reply " + file.string());
    return target;
  }

  std::string absolute(const std::string& path) const {
    const fs::path given(path);
    std::string out = (given.is_absolute() ? given : fs::path(source_) / given).lexically_normal().generic_string();
    // `lib/.` is `lib/`, and the folder that is called `lib` elsewhere.
    if (out.size() > 1 && out.ends_with('/') && !out.ends_with(":/")) out.pop_back();
    return out;
  }

  // The path as a description has it: of the project, or in the build folder as <build>/...
  std::optional<std::string> own_path(const std::string& path) const {
    const std::string whole = absolute(path);
    if (const auto built = build_.relative(whole)) {
      return *built == "." ? "<build>" : "<build>/" + *built;
    }
    return root_.relative(whole);
  }

  std::string plain(const std::string& text) const {
    return root_.without(build_.without(text, "<build>"), "<project>");
  }

  // The commands that `item`, a part of `target`, comes from.
  std::vector<CMakePlace> place(const json& target, const json& item) const {
    std::vector<CMakePlace> out;
    const auto graph = target.find("backtraceGraph");
    if (graph == target.end()) return out;
    const json& nodes = list_at(*graph, "nodes");
    const json& files = list_at(*graph, "files");
    const json& commands = list_at(*graph, "commands");
    for (auto at = number_at(item, "backtrace"); at && *at < nodes.size() && out.size() < 64;
         at = number_at(nodes[*at], "parent")) {
      const json& node = nodes[*at];
      const auto line = number_at(node, "line");
      const auto file = number_at(node, "file");
      if (!line || !file || *file >= files.size() || !files[*file].is_string()) continue;
      const auto command = number_at(node, "command");
      const std::string path = files[*file].get<std::string>();
      out.push_back({own_path(path).value_or(absolute(path)), *line,
                     command && *command < commands.size() && commands[*command].is_string()
                         ? commands[*command].get<std::string>()
                         : std::string()});
    }
    return out;
  }

  void read_cache() {
    const std::string text = read_file(out_.build_dir / "CMakeCache.txt").value_or("");
    for (const std::string_view line : lines_of(text)) {
      if (line.empty() || line.starts_with("//") || line.starts_with("#")) continue;
      const std::size_t equals = line.find('=');
      const std::size_t colon = line.substr(0, equals).rfind(':');
      if (equals == std::string_view::npos || colon == std::string_view::npos) continue;
      const std::string name(line.substr(0, colon));
      out_.cache[name] = line.substr(equals + 1);
      out_.cache_types[name] = line.substr(colon + 1, equals - colon - 1);
    }
    std::error_code error;
    for (fs::directory_iterator it(out_.build_dir / "CMakeFiles", error), end; !error && it != end;
         it.increment(error)) {
      for (const char* language : {"C", "CXX"}) {
        const auto file = read_file(it->path() / ("CMake" + std::string(language) + "Compiler.cmake"));
        if (!file) continue;
        CMakeReader reader(*file);
        while (const auto command = reader.next()) {
          if (command->name == "set" && command->args.size() == 2 &&
              command->args[0] == "CMAKE_" + std::string(language) + "_STANDARD_COMPUTED_DEFAULT") {
            default_standard_[language] = command->args[1];
          }
        }
      }
    }
  }

  void read_subprojects(const json& configuration) {
    const json& directories = list_at(configuration, "directories");
    const json& projects = list_at(configuration, "projects");
    for (std::size_t i = 1; i < projects.size(); ++i) {
      const json& folders = list_at(projects[i], "directoryIndexes");
      if (folders.empty() || !folders.front().is_number_unsigned() ||
          folders.front().get<std::size_t>() >= directories.size()) {
        continue;
      }
      const auto folder = own_path(text_at(directories[folders.front().get<std::size_t>()], "source"));
      if (folder && !folder->starts_with("<build>") && *folder != ".") {
        out_.subprojects.emplace_back(text_at(projects[i], "name"), *folder);
      }
    }
  }

  static std::optional<BuildTarget::Kind> kind_of(const std::string& type) {
    using Kind = BuildTarget::Kind;
    if (type == "EXECUTABLE") return Kind::program;
    if (type == "STATIC_LIBRARY") return Kind::static_library;
    if (type == "SHARED_LIBRARY") return Kind::shared_library;
    if (type == "MODULE_LIBRARY") return Kind::module;
    if (type == "OBJECT_LIBRARY") return Kind::objects;
    if (type == "INTERFACE_LIBRARY") return Kind::interface;
    return std::nullopt;
  }

  void add_include(std::vector<BuildItem>& to, const std::string& path, std::vector<CMakePlace> from) {
    if (const auto own = own_path(path)) to.push_back({*own, std::move(from)});
  }

  CompileGroup read_group(const json& target, const json& given) {
    CompileGroup group;
    group.language = text_at(given, "language");
    for (const json& define : list_at(given, "defines")) {
      group.defines.push_back({plain(text_at(define, "define")), place(target, define)});
    }
    for (const json& include : list_at(given, "includes")) {
      add_include(group.includes, text_at(include, "path"), place(target, include));
    }
    for (const json& fragment : list_at(given, "compileCommandFragments")) {
      std::vector<std::string> words = command_words(text_at(fragment, "fragment"));
      const std::vector<CMakePlace> from = place(target, fragment);
      for (std::size_t i = 0; i < words.size(); ++i) {
        std::string word = words[i];
        if (takes_word(word) && i + 1 < words.size()) word += ' ' + words[++i];
        for (const std::string_view sign : {"-D ", "-D", "/D"}) {
          if (!word.starts_with(sign)) continue;
          group.defines.push_back({plain(word.substr(sign.size())), from});
          word.clear();
        }
        for (const std::string_view sign : {"-I ", "-I", "-isystem ", "/I"}) {
          if (!word.starts_with(sign)) continue;
          add_include(group.includes, word.substr(sign.size()), from);
          word.clear();
        }
        for (const std::string_view sign : {"-iquote ", "-iquote"}) {
          if (!word.starts_with(sign)) continue;
          add_include(group.quoted, word.substr(sign.size()), from);
          word.clear();
        }
        if (word.empty()) continue;
        bool extensions = true;
        if (std::string standard = standard_of(word, extensions); !standard.empty()) {
          group.standard = std::move(standard);
          group.named_standard = true;
          group.extensions = extensions;
          continue;
        }
        if (!is_idle_flag(word)) group.flags.push_back({plain(word), from});
      }
    }
    if (group.standard == "latest") { // of Visual C++; the project said which it wants
      const auto asked = given.find("languageStandard");
      if (asked != given.end()) group.standard = text_at(*asked, "standard");
    }
    if (group.standard.empty()) {
      const auto known = default_standard_.find(group.language);
      if (known != default_standard_.end()) group.standard = known->second;
    }
    return group;
  }

  // The files that a unity source includes, and its group.
  void add_unity(BuildTarget& target, const std::string& file, std::size_t group) {
    const std::string text = read_file(out_.build_dir / file).value_or("");
    for (const std::string_view line : lines_of(text)) {
      if (!line.starts_with("#include \"")) continue;
      const std::size_t end = line.rfind('"');
      if (end <= 10) continue;
      const auto own = own_path(std::string(line.substr(10, end - 10)));
      if (!own) continue;
      const bool built = own->starts_with("<build>/");
      target.sources.push_back({built ? own->substr(8) : *own, built, group, target.from});
    }
  }

  void read_target(const json& given) {
    const auto kind = kind_of(text_at(given, "type"));
    if (!kind) return;
    BuildTarget target;
    target.kind = *kind;
    target.id = text_at(given, "id");
    target.name = text_at(given, "name");
    target.from = place(given, given);
    const auto paths = given.find("paths");
    const auto folder = own_path(paths == given.end() ? std::string(".") : text_at(*paths, "source"));
    if (!folder) return;
    if (folder->starts_with("<build>") || *folder == "_deps" || folder->find("/_deps/") != std::string::npos) {
      return;
    }
    if (target.name.ends_with("-no-window")) return; // of mud's own (gen.cpp)
    target.folder = *folder;
    target.output = target.name;
    if (*kind == BuildTarget::Kind::program) {
      const std::string file = text_at(given, "nameOnDisk");
      if (!file.empty()) target.output = file.ends_with(".exe") ? file.substr(0, file.size() - 4) : file;
    }
    for (const json& group : list_at(given, "compileGroups")) {
      target.groups.push_back(read_group(given, group));
    }
    for (const json& source : list_at(given, "sources")) {
      const auto own = own_path(text_at(source, "path"));
      if (!own) continue;
      const bool built = own->starts_with("<build>/");
      const std::string path = built ? own->substr(8) : *own;
      const auto group = number_at(source, "compileGroupIndex");
      if (!group && !built && path.ends_with(".manifest")) { // the linker's
        CompileGroup manifest;
        manifest.language = "MANIFEST";
        target.groups.push_back(std::move(manifest));
        target.sources.push_back({path, false, target.groups.size() - 1, place(given, source)});
        continue;
      }
      if (!group || *group >= target.groups.size()) {
        if ((built || source.value("isGenerated", false)) && !is_cmakes_own(path) &&
            !path.ends_with(".rule")) {
          target.generated.push_back(file_name(path));
        }
        continue;
      }
      if (built && path.find("/Unity/unity_") != std::string::npos) {
        add_unity(target, path, *group);
        continue;
      }
      if (built && is_cmakes_own(path)) continue;
      target.sources.push_back({path, built || source.value("isGenerated", false), *group,
                                place(given, source)});
    }
    for (const json& item : list_at(given, "dependencies")) {
      target.uses.push_back(text_at(item, "id"));
    }
    for (const char* list : {"linkLibraries", "interfaceLinkLibraries"}) {
      for (const json& item : list_at(given, list)) {
        const std::string text = item.contains("id") ? text_at(item, "id") : text_at(item, "fragment");
        if (text.empty() || std::ranges::find(target.links, text, &BuildItem::text) != target.links.end()) {
          continue;
        }
        target.links.push_back({text, place(given, item)});
      }
    }
    if (const auto link = given.find("link"); link != given.end()) {
      for (const json& fragment : list_at(*link, "commandFragments")) {
        const std::string role = text_at(fragment, "role");
        const std::vector<CMakePlace> from = place(given, fragment);
        std::vector<std::string> words = command_words(text_at(fragment, "fragment"));
        for (std::size_t i = 0; i < words.size(); ++i) {
          std::string word = words[i];
          if (takes_word(word) && i + 1 < words.size()) word += ' ' + words[++i];
          // Where to search says nothing of what is found there.
          if (word.starts_with("-L") || word.starts_with("-F") || word.starts_with("-I") ||
              word.starts_with("-isystem") || word.starts_with("-LIBPATH:") || word.starts_with("/LIBPATH:")) {
            continue;
          }
          // CMAKE_C_FLAGS, which CMake passes to the linker too. Most of them say nothing there.
          if (is_compile_only(word)) continue;
          // Visual C++'s linker is given the compiler's flags as well, and passes over them.
          if (word.starts_with("/D") || word.starts_with("-D") || word.starts_with("/MD") ||
              word.starts_with("-MD") || word.starts_with("/MT") || word.starts_with("-MT")) {
            continue;
          }
          if (role == "libraries" && !(word.starts_with("-") && !word.starts_with("-l") &&
                                       !word.starts_with("-framework "))) {
            // As made_here() has the files of the build: with `/`, which CMake does not write on Windows.
            target.linked.push_back({word.starts_with("-") ? word : fs::path(word).generic_string(), from});
          } else if (!is_idle_flag(word) && !word.starts_with("-l")) {
            target.link_flags.push_back({plain(word), from});
          }
        }
      }
    }
    for (const json& include : list_at(given, "interfaceIncludes")) {
      if (const auto own = own_path(text_at(include, "path"))) target.interface_includes.push_back(*own);
    }
    out_.targets.push_back(std::move(target));
  }

  // Ids become names, what is the project's own goes to `uses`, and its libraries out of the link.
  void finish_links(BuildTarget& target) {
    std::vector<BuildItem> links;
    for (BuildItem& item : target.links) {
      // $<LINK_LIBRARY:FRAMEWORK,Cocoa> is here by its name alone, and whole where a program links.
      const std::string framework = "-framework " + item.text;
      if (std::ranges::any_of(out_.targets, [&](const BuildTarget& each) {
            return std::ranges::find(each.linked, framework, &BuildItem::text) != each.linked.end();
          })) {
        item.text = framework;
      }
      if (out_.find(item.text) != nullptr) {
        target.uses.push_back(item.text);
        continue;
      }
      if (const auto known = imported_.find(item.text); known != imported_.end()) {
        item.text = known->second;
      } else if (item.text.find("::@") != std::string::npos) {
        continue; // a target of the build that is not described
      }
      links.push_back(std::move(item));
    }
    target.links = std::move(links);
    // Also through others: a library's own are no part of what links it in the reply.
    std::vector<std::string> all;
    std::vector<std::string> open = target.uses;
    while (!open.empty()) {
      const std::string id = std::move(open.back());
      open.pop_back();
      const BuildTarget* other = out_.find(id);
      if (other == nullptr || id == target.id || std::ranges::find(all, id) != all.end()) continue;
      all.push_back(id);
      open.insert(open.end(), other->uses.begin(), other->uses.end());
    }
    target.uses = std::move(all);
    std::erase_if(target.linked, [&](const BuildItem& item) {
      const fs::path path(item.text);
      if (item.text.starts_with("-")) return false;
      // Every file of the build folder is made by the build: a library of the project, or object files.
      return path.is_relative() ? item.text.find('/') != std::string::npos || made_here(item.text)
                                : build_.relative(path.generic_string()).has_value();
    });
  }

  // Whether the build makes the library file `name` at the top of its folder (`libimage.a`).
  bool made_here(const std::string& name) {
    if (!outputs_) {
      outputs_.emplace();
      const std::string ninja = read_file(out_.build_dir / "build.ninja").value_or("");
      for (const std::string_view line : lines_of(ninja)) {
        if (!line.starts_with("build ")) continue;
        // Up to the colon that ends the outputs: others are written `$:`.
        std::string word;
        for (std::size_t i = 6; i < line.size(); ++i) {
          const char c = line[i];
          if (c == '$' && i + 1 < line.size()) {
            word += line[++i];
          } else if (c == ' ' || c == ':' || c == '|') {
            // CMake names some twice, as itself and with the whole path, `${cmake_ninja_workdir}<name>`.
            if (word.starts_with("{cmake_ninja_workdir}")) word.erase(0, word.find('}') + 1);
            // On Windows Ninja's files have a backslash in paths.
            if (!word.empty()) outputs_->insert(fs::path(word).generic_string());
            word.clear();
            if (c == ':') break;
          } else {
            word += c;
          }
        }
      }
    }
    return outputs_->contains(name);
  }

  void read_headers() {
    std::error_code error;
    made_here("");
    // What the build makes may be there already or not: its name alone counts.
    std::set<std::string> by_build;
    for (const std::string& output : *outputs_) {
      const std::string whole = fs::path(output).is_absolute()
                                    ? build_.relative(fs::path(output).generic_string()).value_or("")
                                    : output;
      if (!is_header(whole) || is_cmakes_own(whole) || whole.find("${") != std::string::npos) continue;
      by_build.insert(whole);
      out_.headers[file_name(whole)].path = whole;
    }
    std::set<std::string> folders;
    for (const BuildTarget& target : out_.targets) {
      for (const CompileGroup& group : target.groups) {
        for (const auto* includes : {&group.includes, &group.quoted}) {
          for (const BuildItem& include : *includes) {
            if (include.text.starts_with("<build>")) folders.insert(include.text);
          }
        }
      }
      for (const std::string& include : target.interface_includes) {
        if (include.starts_with("<build>")) folders.insert(include);
      }
    }
    for (const std::string& folder : folders) {
      const fs::path top = out_.build_dir / (folder == "<build>" ? "" : folder.substr(8));
      for (fs::recursive_directory_iterator it(top, error), end; !error && it != end; it.increment(error)) {
        const std::string inside =
            it->path().lexically_relative(out_.build_dir).generic_string();
        std::error_code ignored;
        if (it->is_directory(ignored)) {
          if (is_cmakes_own(inside + "/")) it.disable_recursion_pending();
          continue;
        }
        if (!is_header(inside) || by_build.contains(inside)) continue;
        if (auto text = read_file(it->path())) out_.headers[file_name(inside)] = {inside, plain(*text)};
      }
      error.clear();
    }
  }

  void finish_test(BuildTest& test) {
    if (const auto own = own_path(test.from.file)) test.from.file = *own;
    for (auto& [name, value] : test.properties) value = plain(value);
    if (test.discovered) return;
    if (test.args.empty()) return;
    // `./x` is looked for in the build folder of the add_test(); a bare `x` on the PATH.
    fs::path given(test.args.front());
    if (given.is_relative() && given.has_parent_path()) given = fs::path(test.folder) / given;
    const std::string program = given.lexically_normal().generic_string();
    for (std::string& argument : test.args) argument = plain(argument);
    const auto built = build_.relative(program);
    if (!built) return;
    std::string name = file_name(*built);
    if (name.ends_with(".exe")) name.resize(name.size() - 4);
    for (const BuildTarget& target : out_.targets) {
      if (target.kind != BuildTarget::Kind::program || target.output != name) continue;
      test.target = target.name;
      test.args.erase(test.args.begin());
      return;
    }
  }

  Folder root_;
  Folder build_;
  fs::path reply_;
  std::string source_; // CMake's source folder, which the reply's paths are relative to
  std::map<std::string, std::string> default_standard_;
  std::map<std::string, std::string> imported_;
  std::optional<std::set<std::string>> outputs_; // of build.ninja
  BuildDescription out_;
};

// The tests of one file of CTest's, and of those it names.
void read_tests_of(const fs::path& file, int depth, std::vector<BuildTest>& tests) {
  const auto text = read_file(file);
  if (!text || depth > 64) return;
  CMakeReader reader(*text);
  while (const auto command = reader.next()) {
    const std::vector<std::string>& args = command->args;
    if (args.empty()) continue;
    if (command->name == "subdirs") {
      for (const std::string& folder : args) {
        const fs::path path(folder);
        read_tests_of((path.is_absolute() ? path : file.parent_path() / path) / "CTestTestfile.cmake",
                      depth + 1, tests);
      }
    } else if (command->name == "include" && args[0].ends_with("_include.cmake")) {
      // What gtest_discover_tests() and its like leave for after the build.
      read_tests_of(fs::path(args[0]), depth + 1, tests);
    } else if (command->name == "add_test") {
      BuildTest test;
      test.name = args[0];
      test.folder = file.parent_path().generic_string();
      test.args.assign(args.begin() + 1, args.end());
      constexpr std::string_view later = "_NOT_BUILT";
      if (test.name.ends_with(later)) {
        test.name.resize(test.name.size() - later.size());
        test.target = test.name;
        test.args.clear();
        test.discovered = true;
      }
      tests.push_back(std::move(test));
    } else if (command->name == "set_tests_properties" && args.size() > 2) {
      const auto test = std::ranges::find(tests, args[0], &BuildTest::name);
      if (test == tests.end()) continue;
      for (std::size_t i = 2; i + 1 < args.size(); i += 2) {
        if (args[i] == "_BACKTRACE_TRIPLES") {
          // file;line;command, the innermost first
          std::istringstream parts(args[i + 1]);
          std::string line;
          std::getline(parts, test->from.file, ';');
          std::getline(parts, line, ';');
          std::getline(parts, test->from.command, ';');
          for (const char c : line) {
            if (c < '0' || c > '9') break;
            test->from.line = test->from.line * 10 + static_cast<std::size_t>(c - '0');
          }
        } else if (!args[i].starts_with("_")) {
          test->properties[args[i]] = args[i + 1];
        }
      }
    }
  }
}

} // namespace

const BuildTarget* BuildDescription::find(std::string_view id) const {
  const auto found = std::ranges::find(targets, id, &BuildTarget::id);
  return found == targets.end() ? nullptr : &*found;
}

Result<BuildDescription> describe_build(const fs::path& root, const fs::path& build_dir) {
  return Reader(root, build_dir).read();
}

std::vector<BuildTest> read_tests(const fs::path& build_dir) {
  std::vector<BuildTest> tests;
  read_tests_of(build_dir / "CTestTestfile.cmake", 0, tests);
  return tests;
}

std::vector<std::string> command_words(std::string_view text) {
  std::vector<std::string> words;
  std::string word;
  bool any = false;
  char quote = 0;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    // A backslash is part of a path on Windows, unless it stands before a quote.
    if (c == '\\' && i + 1 < text.size() && (text[i + 1] == '"' || text[i + 1] == '\\' || text[i + 1] == '\'')) {
      word += text[++i];
      any = true;
    } else if (quote != 0) {
      if (c == quote) {
        quote = 0;
      } else {
        word += c;
      }
    } else if (c == '"' || c == '\'') {
      quote = c;
      any = true;
    } else if (std::isspace(static_cast<unsigned char>(c)) != 0) {
      if (any) words.push_back(std::move(word));
      word.clear();
      any = false;
    } else {
      word += c;
      any = true;
    }
  }
  if (any) words.push_back(std::move(word));
  return words;
}

std::string standard_of(std::string_view flag, bool& extensions) {
  for (const std::string_view sign : {"-std=", "-std:", "/std:", "--std="}) {
    if (!flag.starts_with(sign)) continue;
    flag.remove_prefix(sign.size());
    extensions = flag.starts_with("gnu");
    flag.remove_prefix(extensions ? 3 : flag.starts_with("c") ? 1 : 0);
    if (flag.starts_with("++")) flag.remove_prefix(2);
    static const std::map<std::string_view, std::string_view> names = {
        {"0x", "11"}, {"1y", "14"}, {"1z", "17"}, {"2a", "20"}, {"2b", "23"}, {"2c", "26"},
        {"9x", "99"}, {"1x", "11"}, {"18", "17"}, {"2x", "23"}, {"2y", "26"}, {"89", "90"},
        {"23preview", "23"}, {"23-preview", "23"}};
    const auto known = names.find(flag);
    return std::string(known == names.end() ? flag : known->second);
  }
  return {};
}

bool is_idle_flag(std::string_view flag) {
  static const std::set<std::string_view> whole = {
      "-g", "-w", "/w", "-c", "-pipe", "-fPIC", "-fPIE", "-fpic", "-fpie", "-pie", "-no-pie", "/nologo",
      "-nologo", "/FS", "-FS", "/bigobj", "-bigobj", "/utf-8", "-utf-8", "/TP", "-TP", "/TC", "-TC",
      "/MP", "-MP", "/EHsc", "-EHsc", "/Gm-", "-pedantic", "-pedantic-errors", "/Gd", "/Oy-", "-MP",
      "/Zc:__cplusplus", "-Zc:__cplusplus", "/c", "-rdynamic", "/debug", "-debug", "/errorReport:queue",
      "/NOLOGO", "/LARGEADDRESSAWARE", "/GS",
      "-dynamiclib", "-bundle", "-shared", "/dll", "-Winvalid-pch", "/GR", "-GR"};
  if (whole.contains(flag)) return true;
  // -Wl, and -Wa, are for the linker and the assembler.
  if (flag.starts_with("-Wl,")) {
    static const std::set<std::string_view> linker = {
        "-Wl,-search_paths_first", "-Wl,-headerpad_max_install_names", "-Wl,--enable-new-dtags"};
    return linker.contains(flag) || flag.starts_with("-Wl,-rpath") || flag.starts_with("-Wl,-soname") ||
           flag.starts_with("-Wl,--dependency-file") || flag.starts_with("-Wl,--push-state") ||
           flag.starts_with("-Wl,--pop-state") || flag.starts_with("-Wl,--whole-archive") ||
           flag.starts_with("-Wl,--no-whole-archive") || flag.starts_with("-Wl,-force_load") ||
           flag.starts_with("-Wl,--out-implib") || flag.starts_with("-Wl,--major-image-version");
  }
  if (flag.starts_with("-Wa,")) return false;
  for (const std::string_view start :
       {"-W", "/W", "-O", "/O", "-g", "/Z7", "-Z7", "/Zi", "-Zi", "/ZI", "-ZI", "/RTC", "-RTC", "/wd",
        "-wd", "/we", "-we", "/wo", "-wo", "-arch ", "-isysroot ", "-mmacosx-version-min", "-target ",
        "--target", "-fdiagnostics", "-fcolor-diagnostics", "-fno-color-diagnostics", "-fansi-escape",
        "-fmessage-length", "/external:", "-external:", "-fmacro-prefix-map", "-ffile-prefix-map",
        "-fdebug-prefix-map", "/Fp", "-Fp", "/Yu", "-Yu", "/Yc", "-Yc", "/Fd", "-Fd", "/Fo", "-Fo",
        "-MF", "-MT ", "-MQ", "/machine:", "-machine:", "/INCREMENTAL", "-INCREMENTAL", "/MANIFEST",
        "-MANIFEST", "/manifest", "/implib:", "-implib:", "/pdb:", "-pdb:", "/version:", "-version:",
        "-compatibility_version", "-current_version", "-install_name", "/subsystem:console",
        "-subsystem:console", "--driver-mode", "-fuse-ld", "--dependent-lib", "-D_DLL", "-D_MT",
        "-fms-runtime-lib", "-Xlinker"}) {
    if (flag.starts_with(start)) return true;
  }
  // The project's own precompiled header, which CMake passes like this.
  return flag.find("cmake_pch") != std::string_view::npos;
}

} // namespace mud
