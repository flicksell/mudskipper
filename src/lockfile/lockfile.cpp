// Reads and writes mud.lock. Rules: docs/contracts/lockfile.md.
#include "lockfile/lockfile.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "tomlplusplus/toml.hpp"

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

std::string ticked(std::string_view text) { return "`" + std::string(text) + "`"; }

// Keeps every error message to a single line even when quoting bad input.
std::string one_line(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else {
      out += c;
    }
  }
  return out;
}

std::string_view describe(const toml::node& node) {
  switch (node.type()) {
    case toml::node_type::string:
      return "a string";
    case toml::node_type::integer:
      return "an integer";
    case toml::node_type::floating_point:
      return "a float";
    case toml::node_type::boolean:
      return "a boolean";
    case toml::node_type::array:
      return "an array";
    case toml::node_type::table:
      return "a table";
    default:
      return "a date or time";
  }
}

// The line, from 1, of the first conflict marker of git in `text`; 0 for none.
std::size_t conflict_line(std::string_view text) {
  for (std::size_t line = 1; !text.empty(); ++line) {
    if (text.starts_with("<<<<<<< ")) {
      return line;
    }
    text.remove_prefix(std::min(text.find('\n'), text.size() - 1) + 1);
  }
  return 0;
}

std::string delete_help(std::string_view file_name) {
  const std::string_view target = file_name.empty() ? names::lockfile : file_name;
  return "delete " + std::string(target) + " so " + std::string(names::tool) +
         " resolves dependencies again";
}

std::unexpected<Error> parse_fail(std::string_view file_name, const toml::source_region& at,
                                  std::string message, std::string help) {
  const std::uint32_t line = at.begin.line > 0 ? at.begin.line : 1;
  std::string where(file_name);
  where += ':';
  where += std::to_string(line);
  return fail(where + ": " + one_line(message), std::move(help), exit_usage);
}

// Formats a TOML basic string deterministically.
std::string toml_string(std::string_view text) {
  static constexpr char hex[] = "0123456789abcdef";
  std::string out;
  out.reserve(text.size() + 2);
  out.push_back('"');
  for (const unsigned char c : text) {
    switch (c) {
      case '\\':
        out += "\\\\";
        break;
      case '"':
        out += "\\\"";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\t':
        out += "\\t";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\r':
        out += "\\r";
        break;
      default:
        if (c < 0x20 || c == 0x7f) {
          out += "\\u00";
          out.push_back(hex[(c >> 4) & 0x0f]);
          out.push_back(hex[c & 0x0f]);
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
  return out;
}

// An index entry's text: a multi-line literal string, which shows the entry as its file has
// it, unless the text cannot be one; then a basic string.
std::string toml_text_block(std::string_view text) {
  const bool literal =
      text.find("'''") == std::string_view::npos && !text.ends_with('\'') &&
      std::none_of(text.begin(), text.end(), [](char c) {
        const auto byte = static_cast<unsigned char>(c);
        return (byte < 0x20 && c != '\n' && c != '\t') || byte == 0x7f;
      });
  if (!literal) {
    return toml_string(text);
  }
  return "'''\n" + std::string(text) + "'''";
}

Result<LockedPackage> parse_package(const toml::table& table, std::string_view file_name,
                                    const std::string& help, std::set<std::string>& seen_names) {
  for (auto&& [key, _] : table) {
    const std::string_view k = key.str();
    if (k != "name" && k != "version" && k != "source" && k != "declared" && k != "url-hash" &&
        k != "in-tree" && k != "populate" && k != "entry") {
      return parse_fail(file_name, key.source(), "unknown key " + ticked(k) + " in [[package]]",
                        help);
    }
  }

  LockedPackage package;

  const toml::node* name_node = table.get("name");
  if (!name_node) {
    return parse_fail(file_name, table.source(), "missing required key `name` in [[package]]",
                      help);
  }
  const auto* name_value = name_node->as_string();
  if (!name_value) {
    return parse_fail(file_name, name_node->source(),
                      "`package.name` must be a string, found " + std::string(describe(*name_node)),
                      help);
  }
  if (!is_package_name(name_value->get())) {
    return parse_fail(file_name, name_node->source(),
                      "invalid package name " + ticked(name_value->get()), help);
  }
  if (!seen_names.insert(name_value->get()).second) {
    return parse_fail(file_name, name_node->source(),
                      "duplicate package " + ticked(name_value->get()), help);
  }
  package.name = name_value->get();

  if (const toml::node* version_node = table.get("version")) {
    const auto* version_value = version_node->as_string();
    if (!version_value) {
      return parse_fail(file_name, version_node->source(),
                        "`package.version` must be a string, found " +
                            std::string(describe(*version_node)),
                        help);
    }
    if (!is_library_version(version_value->get())) {
      return parse_fail(file_name, version_node->source(),
                        "invalid package version " + ticked(version_value->get()), help);
    }
    package.version = version_value->get();
  }

  const toml::node* source_node = table.get("source");
  if (!source_node) {
    return parse_fail(file_name, table.source(), "missing required key `source` in [[package]]",
                      help);
  }
  const auto* source_value = source_node->as_string();
  if (!source_value) {
    return parse_fail(file_name, source_node->source(),
                      "`package.source` must be a string, found " +
                          std::string(describe(*source_node)),
                      help);
  }
  auto pin = parse_source_string(source_value->get());
  if (!pin) {
    return parse_fail(file_name, source_node->source(), std::move(pin.error().message), help);
  }
  package.source = std::move(*pin);

  if (const toml::node* declared_node = table.get("declared")) {
    const auto* declared_value = declared_node->as_boolean();
    if (!declared_value) {
      return parse_fail(file_name, declared_node->source(),
                        "`package.declared` must be a boolean, found " +
                            std::string(describe(*declared_node)),
                        help);
    }
    package.declared = declared_value->get();
  }

  if (const toml::node* hash_node = table.get("url-hash")) {
    const auto* hash_value = hash_node->as_string();
    if (!hash_value || !(package.declared || table.contains("populate")) || package.source.kind != Pin::Kind::url ||
        hash_value->get().find('=') == std::string::npos) {
      return parse_fail(file_name, hash_node->source(),
                        "`package.url-hash` must be a string `<algorithm>=<hash>`, on a declared "
                        "or populated entry with a `url+` source",
                        help);
    }
    package.url_hash = hash_value->get();
  }

  if (const toml::node* in_tree_node = table.get("in-tree")) {
    const auto* in_tree_value = in_tree_node->as_boolean();
    if (!in_tree_value || !package.declared) {
      return parse_fail(file_name, in_tree_node->source(),
                        "`package.in-tree` must be a boolean, on a declared entry", help);
    }
    package.in_tree = in_tree_value->get();
  }

  if (const toml::node* populate_node = table.get("populate")) {
    const auto* populate_value = populate_node->as_string();
    if (!populate_value || populate_value->get().empty()) {
      return parse_fail(file_name, populate_node->source(),
                        "`package.populate` must be the FetchContent name it is populated as",
                        help);
    }
    package.populate = populate_value->get();
  }

  // What a FetchContent declaration asks for has no release and takes no settings of the index.
  if (package.declared || !package.populate.empty()) {
    for (const std::string_view key : {"version", "entry"}) {
      if (const toml::node* node = table.get(key)) {
        return parse_fail(file_name, node->source(),
                          "`package." + std::string(key) + "` cannot be on an entry with " +
                              (package.declared ? "`declared`" : "`populate`") + ", as " +
                              ticked(package.name) + " has it",
                          help);
      }
    }
  }

  if (const toml::node* entry_node = table.get("entry")) {
    const auto* entry_value = entry_node->as_string();
    if (!entry_value) {
      return parse_fail(file_name, entry_node->source(),
                        "`package.entry` must be a string, found " +
                            std::string(describe(*entry_node)),
                        help);
    }
    // A checkout that turned line ends into `\r\n` changes nothing.
    const std::string& text = entry_value->get();
    for (std::size_t i = 0; i < text.size(); ++i) {
      if (!(text[i] == '\r' && i + 1 < text.size() && text[i + 1] == '\n')) {
        package.entry += text[i];
      }
    }
  }
  return package;
}

} // namespace

const LockedPackage* Lockfile::find(std::string_view name) const {
  const auto it = std::find_if(packages.begin(), packages.end(),
                               [name](const LockedPackage& p) { return p.name == name; });
  return it == packages.end() ? nullptr : &*it;
}

void Lockfile::set(LockedPackage package) {
  const auto it = std::lower_bound(
      packages.begin(), packages.end(), package.name,
      [](const LockedPackage& p, std::string_view name) { return p.name < name; });
  if (it != packages.end() && it->name == package.name) {
    *it = std::move(package);
  } else {
    packages.insert(it, std::move(package));
  }
}

bool Lockfile::erase(std::string_view name) {
  const auto it = std::find_if(packages.begin(), packages.end(),
                               [name](const LockedPackage& p) { return p.name == name; });
  if (it == packages.end()) {
    return false;
  }
  packages.erase(it);
  return true;
}

Result<Lockfile> parse_lockfile(std::string_view toml_text, std::string_view file_name) {
  const std::string help = delete_help(file_name);
  try {
    const toml::table root = toml::parse(toml_text);

    // Check format version before unknown keys so a newer lockfile with new fields asks
    // the user to upgrade rather than complaining about an unknown key.
    const toml::node* version_node = root.get("version");
    if (!version_node) {
      return parse_fail(file_name, root.source(), "missing required key `version`", help);
    }
    const auto* version_value = version_node->as_integer();
    if (!version_value) {
      return parse_fail(file_name, version_node->source(),
                        "`version` must be an integer, found " +
                            std::string(describe(*version_node)),
                        help);
    }
    const std::int64_t version = version_value->get();
    if (version > static_cast<std::int64_t>(lockfile_version)) {
      const std::string tool(names::tool);
      return parse_fail(file_name, version_node->source(),
                        "lockfile version " + std::to_string(version) + " is newer than this " +
                            tool + " supports (" + std::to_string(lockfile_version) +
                            "); upgrade " + tool,
                        "upgrade " + tool + " to read this lockfile");
    }
    if (version < 1) {
      return parse_fail(file_name, version_node->source(),
                        "`version` must be at least 1, found " + std::to_string(version), help);
    }

    for (auto&& [key, value] : root) {
      const std::string_view k = key.str();
      if (k == "version" || k == "package") {
        continue;
      }
      const bool is_table = value.is_table() || value.is_array_of_tables();
      const std::string what = is_table ? "unknown table [" + std::string(k) + "]"
                                        : "unknown key " + ticked(k);
      return parse_fail(file_name, key.source(), what, help);
    }

    Lockfile lockfile;
    lockfile.version = static_cast<int>(version);

    if (const toml::node* packages_node = root.get("package")) {
      const auto* packages_array = packages_node->as_array();
      if (!packages_array) {
        return parse_fail(file_name, packages_node->source(),
                          "`package` must be an array of tables, found " +
                              std::string(describe(*packages_node)),
                          help);
      }
      std::set<std::string> seen_names;
      lockfile.packages.reserve(packages_array->size());
      for (const toml::node& element : *packages_array) {
        const auto* table = element.as_table();
        if (!table) {
          return parse_fail(file_name, element.source(),
                            "each `package` entry must be a table, found " +
                                std::string(describe(element)),
                            help);
        }
        auto parsed = parse_package(*table, file_name, help, seen_names);
        if (!parsed) {
          return std::unexpected(std::move(parsed.error()));
        }
        lockfile.packages.push_back(std::move(*parsed));
      }
      std::sort(lockfile.packages.begin(), lockfile.packages.end(),
                [](const LockedPackage& a, const LockedPackage& b) { return a.name < b.name; });
    }

    return lockfile;
  } catch (const toml::parse_error& error) {
    if (const std::size_t line = conflict_line(toml_text); line > 0) {
      const std::string name(file_name.empty() ? names::lockfile : file_name);
      return fail(name + ":" + std::to_string(line) +
                      ": git left a merge conflict here, which is not resolved",
                  "take one side whole with `git checkout --ours " + std::string(names::lockfile) +
                      "` (or `--theirs`), then build: " + std::string(names::tool) +
                      " adds the pins it lacks",
                  exit_usage);
    }
    std::string what(error.description());
    std::replace(what.begin(), what.end(), '\n', ' ');
    if (!what.empty() && what[0] == 'E') {
      what[0] = 'e';
    }
    return parse_fail(file_name, error.source(), "invalid TOML: " + what, help);
  } catch (const std::exception& error) {
    return parse_fail(file_name, toml::source_region{},
                      std::string("invalid TOML: ") + error.what(), help);
  }
}

std::string serialize_lockfile(const Lockfile& lockfile) {
  std::vector<const LockedPackage*> sorted;
  sorted.reserve(lockfile.packages.size());
  for (const LockedPackage& package : lockfile.packages) {
    sorted.push_back(&package);
  }
  std::sort(sorted.begin(), sorted.end(),
            [](const LockedPackage* a, const LockedPackage* b) { return a->name < b->name; });

  std::string out;
  out += "# Generated by ";
  out += names::tool;
  out += ". Do not edit.\n";
  const bool entries = std::any_of(lockfile.packages.begin(), lockfile.packages.end(),
                                   [](const LockedPackage& package) {
                                     return !package.entry.empty();
                                   });
  out += "version = ";
  out += std::to_string(entries ? 2 : 1);
  out += '\n';

  for (const LockedPackage* package : sorted) {
    out += "\n[[package]]\n";
    out += "name = ";
    out += toml_string(package->name);
    out += '\n';
    if (!package->version.empty()) {
      out += "version = ";
      out += toml_string(package->version);
      out += '\n';
    }
    out += "source = ";
    out += toml_string(to_source_string(package->source));
    out += '\n';
    if (package->declared) {
      out += "declared = true\n";
    }
    if (!package->url_hash.empty()) {
      out += "url-hash = ";
      out += toml_string(package->url_hash);
      out += '\n';
    }
    if (package->in_tree) {
      out += "in-tree = true\n";
    }
    if (!package->populate.empty()) {
      out += "populate = ";
      out += toml_string(package->populate);
      out += '\n';
    }
    if (!package->entry.empty()) {
      out += "entry = ";
      out += toml_text_block(package->entry);
      out += '\n';
    }
  }
  return out;
}

Result<Lockfile> load_lockfile(const std::filesystem::path& project_root) {
  return load_lockfile_at(project_root / names::lockfile);
}

Result<Lockfile> load_lockfile_at(const std::filesystem::path& path) {
  std::error_code ec;
  if (!std::filesystem::exists(path, ec) && !ec) {
    return Lockfile{};
  }
  auto text = read_file(path);
  if (!text) {
    return std::unexpected(std::move(text.error()));
  }
  return parse_lockfile(*text, as_named(path).string());
}

Result<bool> save_lockfile(const std::filesystem::path& project_root, const Lockfile& lockfile) {
  return save_lockfile_at(project_root / names::lockfile, lockfile);
}

Result<bool> save_lockfile_at(const std::filesystem::path& path, const Lockfile& lockfile) {
  if (lockfile.packages.empty()) {
    std::error_code ec;
    const bool removed = std::filesystem::remove(path, ec);
    if (ec) {
      return fail("cannot remove " + path.string() + ": " + os_message(ec));
    }
    return removed;
  }
  std::string text = serialize_lockfile(lockfile);
  // A checkout may have given the file the line ends of Windows (git's core.autocrlf): it keeps
  // them, or git would show a change where there is none.
  if (const auto before = read_file(path)) {
    const std::size_t end = before->find('\n');
    if (end != std::string::npos && end > 0 && (*before)[end - 1] == '\r') {
      std::string with_returns;
      for (const char c : text) {
        with_returns += c == '\n' ? "\r\n" : std::string(1, c);
      }
      text = std::move(with_returns);
    }
  }
  return write_file_if_changed(path, text);
}

} // namespace mud
