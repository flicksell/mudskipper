// What an entry of mud.lock may do: the one place where one becomes a pin that a build uses.
// Rules: docs/contracts/lockfile.md, "What an entry may do".
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "deps/plan.hpp"
#include "util/names.hpp"

namespace mud::deps {
namespace {

std::string ticked(std::string_view name) { return "`" + std::string(name) + "`"; }

std::string lower(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  return out;
}

// `text` with every occurrence of `from` replaced by `to`.
std::string replace_all(std::string text, std::string_view from, std::string_view to) {
  if (from.empty()) {
    return text;
  }
  for (std::size_t at = text.find(from); at != std::string::npos;
       at = text.find(from, at + to.size())) {
    text.replace(at, from.size(), to);
  }
  return text;
}

// The numbers in `text`, without leading zeros: "curl-8_024_0" gives 8, 24, 0.
std::vector<std::string> numbers_in(std::string_view text) {
  std::vector<std::string> out;
  bool inside = false;
  for (const char c : text) {
    if (c < '0' || c > '9') {
      inside = false;
      continue;
    }
    if (!inside) {
      out.emplace_back();
    } else if (out.back() == "0") {
      out.back().clear();
    }
    inside = true;
    out.back() += c;
  }
  return out;
}

// Whether `tag` holds the numbers of `version` in a row, whatever is between them; zeros at the
// end of the version may be missing ("v3.2" for 3.2.0).
bool tag_spells(std::string_view tag, std::string_view version) {
  std::vector<std::string> wanted = numbers_in(version);
  while (wanted.size() > 1 && wanted.back() == "0") {
    wanted.pop_back();
  }
  const std::vector<std::string> numbers = numbers_in(tag);
  return std::search(numbers.begin(), numbers.end(), wanted.begin(), wanted.end()) !=
         numbers.end();
}

bool is_commit(std::string_view text) {
  return text.size() == 40 && std::all_of(text.begin(), text.end(), [](char c) {
           return std::isxdigit(static_cast<unsigned char>(c)) != 0;
         });
}

// A git pin whose ref is a commit, whatever kind of ref the lockfile calls it, must have pinned
// that commit.
bool commit_fits_ref(const Pin& pin) {
  return pin.kind != Pin::Kind::git || (pin.ref_kind != "rev" && !is_commit(pin.ref)) ||
         lower(pin.ref) == pin.commit;
}

// Whether a pin's commit is only the lockfile's word: its ref is a name, which the remote
// resolves.
bool named_ref(const Pin& pin) {
  return pin.kind == Pin::Kind::git && pin.ref_kind != "rev" && !is_commit(pin.ref);
}

// Whether `locked`, an entry with a version, comes from where the index's release (`index`, its
// pin, and `index_version`) comes from. The index's own version must be its exact pin. Another
// version (a lockfile behind the index, or written with a newer index) must come from the same
// repository, by the same kind of ref, whose tag spells that version when the index's tag spells
// the index's; or from the archive URL the index entry gives with its version replaced.
bool from_index_source(const Pin& index, std::string_view index_version, const Pin& pin,
                       std::string_view version) {
  if (pin.kind != index.kind) {
    return false;
  }
  if (version == index_version) {
    return index.kind == Pin::Kind::git
               ? pin.url == index.url && pin.ref_kind == index.ref_kind && pin.ref == index.ref &&
                     pin.commit == index.commit
               : pin.url == index.url && pin.sha256 == index.sha256;
  }
  if (index.kind == Pin::Kind::git) {
    return pin.url == index.url && pin.ref_kind == index.ref_kind && commit_fits_ref(pin) &&
           (index.ref_kind != "tag" || !tag_spells(index.ref, index_version) ||
            tag_spells(pin.ref, version));
  }
  return pin.url == replace_all(index.url, index_version, version);
}

std::string refused(const LockedPackage& locked, std::string_view instead) {
  return std::string(names::lockfile) + " pinned " + ticked(locked.name) + " to " +
         to_source_string(locked.source) + ", which is not " + std::string(instead) +
         "; it is pinned again";
}

// The source of an entry that the manifest or the index asks for with `spec`.
LockAnswer answer_spec(const PackageSpec& spec, const LockedPackage& locked) {
  LockAnswer out;
  const auto keep = [&](bool proven) {
    out.package = LockedPackage{spec.name, locked.version, locked.source};
    // Text to write back: what it says is judged by recorded_entry.
    out.package->entry = locked.entry;
    out.proven = proven;
    return out;
  };
  if (spec.from_index) {
    if (is_version(locked.version) &&
        (spec.min_version.empty() || !is_version(spec.min_version) ||
         compare_versions(locked.version, spec.min_version) >= 0)) {
      if (from_index_source(spec.source, spec.index_version, locked.source, locked.version)) {
        return keep(locked.version == spec.index_version ||
                    locked.source.kind != Pin::Kind::git);
      }
      out.warning = refused(locked, "where the index's " + ticked(spec.name) + " comes from (" +
                                        spec.source.url + ")");
    }
    return out;
  }
  const Pin& wanted = spec.source;
  if (!locked.version.empty() || locked.source.kind != wanted.kind ||
      locked.source.url != wanted.url) {
    return out;
  }
  const bool same = wanted.kind == Pin::Kind::git
                        ? locked.source.ref_kind == wanted.ref_kind &&
                              locked.source.ref == wanted.ref
                        : locked.source.sha256 == wanted.sha256;
  if (same && commit_fits_ref(locked.source)) {
    return keep(!named_ref(locked.source));
  }
  if (same) {
    out.warning = refused(locked, "the commit mud.toml gives");
  }
  return out;
}

// Whether `source`, checked against `url_hash`, is what `declaration` asks for.
bool declares(const Declaration& declaration, const Pin& source, std::string_view url_hash) {
  if (source.url != declaration.url) {
    return false;
  }
  if (declaration.git) {
    return source.kind == Pin::Kind::git && source.ref == declaration.ref &&
           commit_fits_ref(source);
  }
  if (source.kind != Pin::Kind::url) {
    return false;
  }
  if (declaration.hash.empty()) {
    return true;
  }
  const auto hash = parse_url_hash(declaration.hash);
  return hash && (hash->algorithm == "SHA256" ? hash->hex == source.sha256
                                              : hash->recorded() == url_hash);
}

} // namespace

Result<LockAnswer> ask_lockfile(const LockQuestion& question, const LockedPackage& locked) {
  // Every key of an entry, by name: one added to LockedPackage does not compile here until it
  // is decided what it is checked against. What is not copied below is not used.
  const auto& [name, version, source, declared, url_hash, entry, in_tree, populate] = locked;
  if (name != question.name) {
    return LockAnswer{};
  }
  if (question.spec != nullptr) {
    if (!declared && !populate.empty()) {
      return fail(std::string(names::lockfile) + ": the entry of " + ticked(name) +
                      " has `populate`, but " + ticked(name) + " is a package of " +
                      (question.spec->from_index ? "the index" : std::string(names::manifest)),
                  "delete the entry: the next build pins " + ticked(name) + " again", exit_usage);
    }
    // One of a declaration gives way to mud.toml and the index.
    return declared ? LockAnswer{} : answer_spec(*question.spec, locked);
  }
  const Declaration& declaration = *question.declaration;
  const std::string wanted = declaration.populate ? declaration.name : std::string();
  LockAnswer out;
  if (declared == question.of_dependency || !version.empty() || !entry.empty() ||
      lower(populate) != lower(wanted) || !declares(declaration, source, url_hash)) {
    return out; // pinned again from the declaration
  }
  LockedPackage package;
  package.name = name;
  package.source = source;
  package.declared = declared;
  package.populate = wanted;
  package.in_tree = declared && in_tree;
  if (!declaration.git && !declaration.hash.empty() && declared_sha256(declaration.hash).empty()) {
    package.url_hash = url_hash;
  }
  out.proven = !named_ref(source) && package.url_hash.empty();
  out.package = std::move(package);
  return out;
}

Result<PinPlan> plan_pin(const PackageSpec& spec, const LockedPackage* locked) {
  PinPlan plan;
  if (locked != nullptr) {
    auto answer = ask_lockfile(LockQuestion{spec.name, &spec}, *locked);
    if (!answer) {
      return std::unexpected(answer.error());
    }
    plan.warning = std::move(answer->warning);
    if (answer->package) {
      plan.package = std::move(*answer->package);
      plan.proven = answer->proven;
      // The entry the settings came from is recorded: one written before mud.lock recorded
      // entries, or MUD_REGISTRY's, which answers instead of the recorded one (lockfile.md,
      // "Index entries"); when the index still has the release that is pinned.
      if (plan.package.entry != spec.index_entry && !spec.index_entry.empty() &&
          (!spec.from_index || locked->version == spec.index_version)) {
        plan.package.entry = spec.index_entry;
        plan.action = PinPlan::Action::set;
      }
      return plan;
    }
  }
  plan.action = PinPlan::Action::set;
  plan.package = LockedPackage{spec.name, spec.from_index ? spec.index_version : std::string(),
                               spec.source};
  plan.package.entry = spec.index_entry;
  Pin& source = plan.package.source;
  if (!spec.from_index && source.kind == Pin::Kind::git) {
    if (source.ref_kind == "rev") {
      // A rev is already the commit: nothing to ask the remote.
      source.commit = lower(source.ref);
    } else {
      source.commit.clear();
      plan.action = PinPlan::Action::resolve;
    }
  }
  return plan;
}

// ---------------------------------------------------------------------------- index entries

namespace {

// ON, OFF or a whole number: a value that can name no program, file, flag or target.
bool is_switch(std::string_view value) {
  if (value == "ON" || value == "OFF") {
    return true;
  }
  return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
    return c >= '0' && c <= '9';
  });
}

// One word: no path, no list, no flag, no expression.
bool is_word(std::string_view value) {
  return (value.empty() || value.front() != '-') &&
         std::all_of(value.begin(), value.end(), [](char c) {
           return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '.' ||
                  c == '+' || c == '-';
         });
}

// The first of `recorded`, CMake variables, that a recorded entry may not set as it does, beside
// `index`'s; empty when there is none. `added`: whether it may set a switch the index does not.
std::string refused_variable(const std::map<std::string, std::string>& recorded,
                             const std::map<std::string, std::string>& index, bool added) {
  for (const auto& [name, value] : recorded) {
    const auto today = index.find(name);
    if (today != index.end() && today->second == value) {
      continue;
    }
    const bool allowed = !name.starts_with("CMAKE_") &&
                         (today != index.end() ? is_switch(value) || is_word(value)
                                               : added && is_switch(value));
    if (!allowed) {
      return name;
    }
  }
  return {};
}

} // namespace

RecordedEntry recorded_entry(const IndexEntry& recorded, const IndexEntry& index,
                             const LockedPackage& locked) {
  RecordedEntry out;
  if (locked.declared || !locked.populate.empty() || index.name != locked.name) {
    return out;
  }
  // The release the lockfile pins, from where the index has it, which ask_lockfile says as well.
  // Without a version the source is mud.toml's, and the entry gives only settings.
  const bool pinned = !locked.version.empty();
  if (pinned && !from_index_source(index.source, index.version, locked.source, locked.version)) {
    return out;
  }
  const Pin& pin = locked.source;
  const Pin& own = recorded.source;
  const Settings& mine = recorded.settings;
  const Settings& theirs = index.settings;
  const std::pair<bool, std::string_view> same[] = {
      {recorded.name == locked.name, "name"},
      {pinned ? recorded.version == locked.version && own.kind == pin.kind &&
                   own.url == pin.url && own.ref_kind == pin.ref_kind && own.ref == pin.ref &&
                   own.commit == pin.commit && own.sha256 == pin.sha256
              : from_index_source(index.source, index.version, own, recorded.version),
       "release"},
      {recorded.repositories == index.repositories, "repositories"},
      {recorded.systems == index.systems, "systems"},
      {mine.find == theirs.find, "find"},
      {mine.module_only == theirs.module_only, "module-only"},
      {mine.vendor == theirs.vendor, "vendor"},
      {mine.submodules == theirs.submodules, "submodules"},
      {mine.build == theirs.build, "build"},
      {mine.deps == theirs.deps, "deps"},
      {mine.sources == theirs.sources, "sources"},
      {mine.commands == theirs.commands, "commands"},
  };
  for (const auto& [is_same, key] : same) {
    if (!is_same) {
      out.refused = key == "release" ? (pinned ? "it is not the release that is pinned"
                                               : "it is not a release the index names")
                                     : "its " + ticked(key) + " is not the index's";
      return out;
    }
  }
  std::string variable = refused_variable(mine.options, theirs.options, true);
  if (variable.empty()) {
    variable = refused_variable(mine.find_variables, theirs.find_variables, false);
  }
  if (!variable.empty()) {
    out.refused = "it sets " + ticked(variable) + " to something the index does not";
    return out;
  }
  // The index's entry, with what a recorded one may say of its own: a setting added to an entry
  // is the index's until it is named here.
  IndexEntry entry = index;
  entry.text = recorded.text;
  if (pinned) {
    entry.version = locked.version;
    entry.source = locked.source;
  }
  entry.settings.options = mine.options;
  entry.settings.find_variables = mine.find_variables;
  entry.settings.targets = mine.targets;
  entry.settings.components = mine.components;
  entry.settings.subdir = mine.subdir;
  entry.settings.aliases = mine.aliases;
  entry.settings.trim = mine.trim;
  out.entry = std::move(entry);
  return out;
}

// ---------------------------------------------------------------------------- declarations

std::optional<Declaration> declaration_written(const Declaration& written,
                                               const LockedPackage& locked) {
  // What a variable gives is known only to the configure, which makes the declaration itself.
  Declaration literal = written;
  literal.populate = !locked.populate.empty();
  if (literal.ref.find("${") != std::string::npos) {
    literal.ref = locked.source.ref;
  }
  if (literal.hash.find("${") != std::string::npos) {
    literal.hash = locked.url_hash;
  }
  auto answer = ask_lockfile(LockQuestion{locked.name, nullptr, &literal}, locked);
  if (!answer || !answer->package) {
    return std::nullopt;
  }
  return literal;
}

Pin asked_pin(const LockedPackage& package) {
  Pin pin = package.source;
  // A release of the index without a tag names a commit and nothing it was pinned from.
  if (pin.kind == Pin::Kind::git && !package.version.empty() && pin.ref_kind.empty()) {
    pin.ref_kind = "rev";
    pin.ref = pin.commit;
  }
  return pin;
}

std::string pin_claim(const LockedPackage& package) {
  return to_source_string(asked_pin(package)) +
         (package.url_hash.empty() ? "" : "\n" + package.url_hash);
}

} // namespace mud::deps
