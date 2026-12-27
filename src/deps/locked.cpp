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

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_separator(char c) { return c == '.' || c == '_' || c == '-'; }

// What is before and after a version in a tag, in lower case.
struct Around {
  std::string before;
  std::string after;
};

// The words of `text`, without those that say only that a version or a release follows.
std::vector<std::string> naming_words(std::string_view text) {
  std::vector<std::string> out;
  std::string word;
  const auto end_word = [&] {
    static constexpr std::string_view usual[] = {"v",       "ver",    "version", "r",
                                                 "rel",     "release", "stable",  "final"};
    if (!word.empty() && std::ranges::find(usual, word) == std::end(usual)) {
      out.push_back(word);
    }
    word.clear();
  };
  for (const char c : lower(text)) {
    if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
      word += c;
    } else {
      end_word();
    }
  }
  end_word();
  return out;
}

bool has_digit(std::string_view text) { return std::ranges::any_of(text, is_digit); }

// What is left of `text` once it has spelled `suffix`, the letter and the pre-release of a version
// ("w", "-rc1"), in any case and with any separators ("RC.1"); none when it does not.
std::optional<std::string_view> after_suffix(std::string_view text, std::string_view suffix) {
  char last = 0;
  for (const char c : suffix) {
    if (is_separator(c)) {
      continue;
    }
    while (!text.empty() && is_separator(text.front())) {
      text.remove_prefix(1);
    }
    if (text.empty() || lower(text.substr(0, 1)) != lower(std::string_view(&c, 1))) {
      return std::nullopt;
    }
    last = c;
    text.remove_prefix(1);
  }
  // "rc1" is no part of "rc10", nor "b" of "beta".
  if (last != 0 && !text.empty() &&
      (is_digit(last) ? is_digit(text.front())
                      : std::isalpha(static_cast<unsigned char>(text.front())) != 0)) {
    return std::nullopt;
  }
  return text;
}

// Everywhere `tag` spells `version`: all of its numbers, one separator (`.`, `_` or `-`) between
// two, zeros at the end of either left out or added ("v3.2" for 3.2.0), then its letter and its
// pre-release, and no part of a longer number or version; or a date written as one number
// ("20200207" for 2020.2.7).
std::vector<Around> spellings(std::string_view tag, std::string_view version) {
  const std::size_t numbered = std::min(version.find_first_not_of("0123456789."), version.size());
  const std::string_view suffix = version.substr(numbered);
  std::vector<std::string> wanted = numbers_in(version.substr(0, numbered));
  while (wanted.size() > 1 && wanted.back() == "0") {
    wanted.pop_back();
  }
  struct Number {
    std::size_t begin;
    std::size_t end;
    std::string value;
  };
  std::vector<Number> numbers;
  for (std::size_t at = 0; at < tag.size();) {
    if (!is_digit(tag[at])) {
      ++at;
      continue;
    }
    const std::size_t begin = at;
    while (at < tag.size() && is_digit(tag[at])) {
      ++at;
    }
    numbers.push_back({begin, at, numbers_in(tag.substr(begin, at - begin)).front()});
  }
  const auto joined = [&](std::size_t index) { // to the number before it
    return numbers[index].begin == numbers[index - 1].end + 1 &&
           is_separator(tag[numbers[index - 1].end]);
  };
  std::string date;
  if (wanted.size() == 3 && wanted[0].size() == 4 && wanted[1].size() <= 2 &&
      wanted[2].size() <= 2) {
    date = wanted[0] + std::string(2 - wanted[1].size(), '0') + wanted[1] +
           std::string(2 - wanted[2].size(), '0') + wanted[2];
  }

  std::vector<Around> out;
  for (std::size_t first = 0; first < numbers.size(); ++first) {
    std::size_t last = first;
    if (date.empty() || numbers[first].value != date) {
      std::size_t matched = 0;
      while (matched < wanted.size() && first + matched < numbers.size() &&
             numbers[first + matched].value == wanted[matched] &&
             (matched == 0 || joined(first + matched))) {
        ++matched;
      }
      if (matched < wanted.size()) {
        continue;
      }
      last = first + matched - 1;
      while (last + 1 < numbers.size() && numbers[last + 1].value == "0" && joined(last + 1)) {
        ++last;
      }
    }
    const std::string_view before = tag.substr(0, numbers[first].begin);
    const std::string_view after = tag.substr(numbers[last].end);
    // A number that only a separator parts from it belongs to the same version, unless letters
    // make it a name ("hdf5_2.1.0", "pcre2-10.50").
    if (first > 0 && joined(first)) {
      const std::size_t start = before.substr(0, before.size() - 1).find_last_of("._-/");
      const std::string_view word = before.substr(start == std::string_view::npos ? 0 : start + 1);
      if (before.back() == '.' || is_digit(word.front())) {
        continue;
      }
    }
    if (after.size() > 1 && (after[0] == '.' || after[0] == '_') && is_digit(after[1])) {
      continue;
    }
    if (const auto rest = after_suffix(after, suffix)) {
      out.push_back({lower(before), lower(*rest)});
    }
  }
  return out;
}

// Whether `tag`, of the repository at `url`, is that of the release `version`, when `index_tag`
// is that of `index_version`. What is around the version must be what is around it in the
// index's tag, or only the usual words ("v", "release-") and the repository's name: another name
// is another library of the same repository, and another number another version. A number after
// the version in the index's tag may be any of its length ("json-c-0.19-20260627").
bool tag_fits(std::string_view index_tag, std::string_view index_version, std::string_view url,
              std::string_view tag, std::string_view version) {
  while (url.ends_with('/')) {
    url.remove_suffix(1);
  }
  if (url.ends_with(".git")) {
    url.remove_suffix(4);
  }
  const std::vector<std::string> repository =
      naming_words(url.substr(url.find_last_of("/:") + 1)); // 0 when there is none
  const auto shape = [](std::string text) {
    std::ranges::replace_if(text, is_digit, '0');
    return text;
  };
  const auto fits = [&](const Around& own, const Around& other) {
    const std::vector<std::string> name = naming_words(other.before);
    const bool named = has_digit(other.before)
                           ? name == naming_words(own.before) && !other.before.ends_with('.')
                           : name.empty() || name == naming_words(own.before) ||
                                 name == repository;
    return (other.before == own.before || named) &&
           (shape(other.after) == shape(own.after) || naming_words(other.after).empty());
  };
  const std::vector<Around> theirs = spellings(index_tag, index_version);
  const std::vector<Around> found = spellings(tag, version);
  return std::ranges::any_of(theirs, [&](const Around& own) {
    return std::ranges::any_of(found, [&](const Around& other) { return fits(own, other); });
  });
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
// repository, by the same kind of ref, and its tag must be that version's (tag_fits); or from the
// archive URL the index entry gives with its version replaced. Where the index's own tag or URL
// does not spell its version, nothing says which another version is, and there is none.
bool from_index_source(const Pin& index, std::string_view index_version, const Pin& pin,
                       std::string_view version) {
  if (pin.kind != index.kind) {
    return false;
  }
  if (compare_versions(version, index_version) == 0) {
    return index.kind == Pin::Kind::git
               ? pin.url == index.url && pin.ref_kind == index.ref_kind && pin.ref == index.ref &&
                     pin.commit == index.commit
               : pin.url == index.url && pin.sha256 == index.sha256;
  }
  if (index.kind == Pin::Kind::git) {
    return pin.url == index.url && pin.ref_kind == index.ref_kind && commit_fits_ref(pin) &&
           (index.ref_kind != "tag" ||
            tag_fits(index.ref, index_version, index.url, pin.ref, version));
  }
  return index.url.find(index_version) != std::string::npos &&
         pin.url == replace_all(index.url, index_version, version);
}

std::string refused(const LockedPackage& locked, std::string_view instead) {
  return std::string(names::lockfile) + " pinned " + ticked(locked.name) + " to " +
         to_source_string(locked.source) + ", which is not " + std::string(instead) +
         "; it is pinned again";
}

// Whether the version that is locked stays when `minimum` is asked for (empty: none is). `exact`:
// that very version is to be used, and the index has it.
bool keeps_version(std::string_view locked, std::string_view minimum, bool exact) {
  if (!is_library_version(minimum)) {
    return true;
  }
  const int order = compare_versions(locked, minimum);
  return exact ? order == 0 : order >= 0;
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
    if (is_library_version(locked.version) &&
        keeps_version(locked.version, spec.min_version,
                      spec.settled && is_library_version(spec.min_version) &&
                          compare_versions(spec.index_version, spec.min_version) == 0)) {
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
  if (source.kind == Pin::Kind::path) {
    return true; // a folder, which pins nothing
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

bool from_same_source(const IndexEntry& index, const LockedPackage& locked) {
  return is_library_version(locked.version) &&
         from_index_source(index.source, index.version, locked.source, locked.version);
}

Result<Selection> select_versions(const Index& index, const std::vector<ManifestDep>& entries,
                                  const Minimums& minimums, const Lockfile& lockfile,
                                  bool trying) {
  Selection selection;
  std::vector<IndexEntry> recorded; // taken from the lockfile
  for (const IndexEntry* newest : index.libraries()) {
    const std::string& name = newest->name;
    const auto asked = minimums.find(name);
    const std::string minimum = asked == minimums.end() ? std::string() : asked->second;
    const ManifestDep* asks = manifest_entry(entries, name);
    const LockedPackage* locked = lockfile.find(name);
    const IndexEntry* entry = nullptr;
    if (locked != nullptr && !locked->declared && locked->populate.empty()) {
      const bool pinned = is_library_version(locked->version);
      auto parsed = trying || locked->entry.empty()
                        ? Result<IndexEntry>(fail(""))
                        : read_index_entry(locked->entry, name + ".toml");
      if (!parsed && !parsed.error().message.empty()) {
        selection.warnings.push_back(
            std::string(names::lockfile) + ": the index entry recorded for " + ticked(name) +
            " does not load, so the index's is used: " + parsed.error().message);
      }
      // The index's entry of the pinned version. What it lacks is held against its newest.
      const std::string& version = pinned ? locked->version : parsed ? parsed->version : minimum;
      const IndexEntry* own = is_library_version(version) ? index.find(name, version) : nullptr;
      const IndexEntry& known = own != nullptr ? *own : *newest;
      // The version that [overrides] settles, when the index has it.
      const IndexEntry* named =
          asks != nullptr && settles_version(*asks) ? index.find(name, minimum) : nullptr;
      if (pinned && (own != nullptr || from_same_source(known, *locked)) &&
          keeps_version(locked->version, minimum, named != nullptr && named->withdrawn.empty())) {
        entry = &known;
        selection.kept.insert(name);
      } else if (!pinned && (asks != nullptr ? asks->source.has_value() : minimum.empty())) {
        entry = &known; // a source of its own, which takes the settings of a version alone
        if (asks == nullptr) {
          selection.settings_only.insert(name);
        }
      }
      if (entry != nullptr && parsed) {
        RecordedEntry usable = recorded_entry(*parsed, known, *locked);
        if (usable.entry) {
          // From here on the index names this release, on the lockfile's word.
          if (own == nullptr && pinned) {
            selection.unproven.insert(name);
          }
          recorded.push_back(std::move(*usable.entry));
          continue;
        }
        if (!usable.refused.empty()) {
          selection.warnings.push_back(
              "the index entry " + std::string(names::lockfile) + " records for " + ticked(name) +
              " is not used, because " + usable.refused +
              ": the package is built with the index's settings");
        }
      }
    }
    if (entry == nullptr) {
      std::string passed_over;
      const auto chosen = choose_version(index, name, minimum, &passed_over);
      entry = chosen ? *chosen : newest;
      if (!passed_over.empty()) {
        selection.warnings.push_back(std::move(passed_over));
      }
    }
    selection.index.entries.push_back(*entry);
  }
  selection.index.fetched = index.fetched;
  if (!recorded.empty()) {
    auto laid = with_locked_entries(selection.index, std::move(recorded));
    if (!laid) {
      return std::unexpected(laid.error());
    }
    laid->fetched = index.fetched;
    selection.index = std::move(*laid);
  }
  return selection;
}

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
      // A source of mud.toml's own is not changed by them.
      {!pinned || recorded.changes.patches == index.changes.patches, "patches"},
      {!pinned || recorded.changes.files == index.changes.files, "files"},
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
