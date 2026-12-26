// Default-target selection rule. See docs/contracts/interception.md, "Default targets".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

#include "util/result.hpp"

namespace mud {
namespace {

std::string ascii_lower(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    const auto c = static_cast<unsigned char>(ch);
    if (c >= 'A' && c <= 'Z') {
      out.push_back(static_cast<char>(c - 'A' + 'a'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

bool is_library_type(std::string_view type) {
  return type == "STATIC_LIBRARY" || type == "SHARED_LIBRARY" || type == "INTERFACE_LIBRARY" ||
         type == "UNKNOWN_LIBRARY" || type == "MODULE_LIBRARY" || type == "OBJECT_LIBRARY";
}

// A name as libraries vary it: without regard to case, separators and a `lib` in front, and with
// `drop_static` a `static` behind: `c-ares` and `cares` are the same, `libzstd_static` and `zstd`.
std::string plain_name(std::string_view text, bool drop_static) {
  std::string out = ascii_lower(text);
  std::erase_if(out, [](char c) { return c == '-' || c == '_' || c == '.' || c == ':'; });
  if (drop_static && out.ends_with("static")) {
    out.resize(out.size() - std::string_view("static").size());
  }
  if (out.starts_with("lib")) {
    out.erase(0, 3);
  }
  return out;
}

} // namespace

DefaultTargets default_targets(std::string_view name, const std::vector<std::string>& find,
                               const std::vector<ExportedPackage>& packages) {
  // Collect unique targets across all exported packages, sorted by name for determinism.
  std::vector<ExportedTarget> all_targets;
  std::unordered_set<std::string> seen;
  for (const ExportedPackage& pkg : packages) {
    for (const ExportedTarget& target : pkg.targets) {
      if (seen.insert(target.name).second) {
        all_targets.push_back(target);
      }
    }
  }
  std::sort(all_targets.begin(), all_targets.end(),
            [](const ExportedTarget& a, const ExportedTarget& b) { return a.name < b.name; });

  // Clause 2: if the entry exports exactly one library target, pick that one.
  // Executables and aliases are not counted.
  const ExportedTarget* only_lib = nullptr;
  int real_lib_count = 0;
  for (const ExportedTarget& target : all_targets) {
    if (is_library_type(target.type) && target.alias_of.empty()) {
      only_lib = &target;
      ++real_lib_count;
    }
  }
  if (real_lib_count == 1) {
    return DefaultTargets{{only_lib->name}, DefaultRule::only_library};
  }

  // Clause 3: a library target (including aliases) named <X>::<X>, else <X>, compared without
  // regard to case, where <X> is the package name, else each of its `find` names in order.
  std::vector<const ExportedTarget*> library_targets;
  std::vector<std::string> library_names_lower;
  for (const ExportedTarget& target : all_targets) {
    if (is_library_type(target.type)) {
      library_targets.push_back(&target);
      library_names_lower.push_back(ascii_lower(target.name));
    }
  }

  const auto match_lower = [&](std::string_view wanted_lower) -> const ExportedTarget* {
    for (std::size_t i = 0; i < library_targets.size(); ++i) {
      if (library_names_lower[i] == wanted_lower) {
        return library_targets[i];
      }
    }
    return nullptr;
  };

  std::vector<std::string_view> candidates;
  if (!name.empty()) {
    candidates.push_back(name);
  }
  for (const std::string& find_name : find) {
    if (!find_name.empty()) {
      candidates.push_back(find_name);
    }
  }

  for (const std::string_view candidate : candidates) {
    const std::string lower = ascii_lower(candidate);
    if (const ExportedTarget* hit = match_lower(lower + "::" + lower)) {
      return DefaultTargets{{hit->name}, DefaultRule::named};
    }
    if (const ExportedTarget* hit = match_lower(lower)) {
      return DefaultTargets{{hit->name}, DefaultRule::named};
    }
  }

  // Clause 4: the one library target whose last part is such a name but for how it is spelled
  // (`zstd::libzstd_static`, `CURL::libcurl_static`), or whose whole name is (`Qt6::Svg` for
  // `Qt6Svg`). Several are no choice, and aliases of one target are not counted. One that does not
  // say `static` comes first: where a library has both, it is the name it gives its users.
  for (const bool drop_static : {false, true}) {
    for (const std::string_view candidate : candidates) {
      const std::string wanted = plain_name(candidate, drop_static);
      const auto named = [&](std::string_view text) {
        return plain_name(text, drop_static) == wanted;
      };
      const ExportedTarget* hit = nullptr;
      int hits = 0;
      for (const ExportedTarget* target : library_targets) {
        const std::string_view whole = target->name;
        const std::size_t colons = whole.rfind("::");
        const std::string_view last =
            colons == std::string_view::npos ? whole : whole.substr(colons + 2);
        if (target->alias_of.empty() && !wanted.empty() && (named(last) || named(whole))) {
          hit = target;
          ++hits;
        }
      }
      if (hits == 1) {
        return DefaultTargets{{hit->name}, DefaultRule::spelled};
      }
    }
  }

  // Clause 5: otherwise none.
  return DefaultTargets{{}, DefaultRule::none};
}

Result<std::vector<std::string>> select_targets(std::string_view name,
                                                const std::vector<std::string>& find,
                                                const std::vector<ExportedPackage>& packages,
                                                const std::vector<std::string>& configured) {
  if (configured.empty()) {
    return default_targets(name, find, packages).targets;
  }

  std::unordered_set<std::string> exported;
  std::vector<std::string> libraries;
  std::unordered_set<std::string> seen_libraries;
  for (const ExportedPackage& pkg : packages) {
    for (const ExportedTarget& target : pkg.targets) {
      exported.insert(target.name);
      if (is_library_type(target.type) && seen_libraries.insert(target.name).second) {
        libraries.push_back(target.name);
      }
    }
  }
  std::sort(libraries.begin(), libraries.end());

  constexpr std::size_t kMaxListed = 20;
  for (const std::string& wanted : configured) {
    if (exported.contains(wanted)) {
      continue;
    }
    std::string listed;
    const std::size_t shown = std::min(libraries.size(), kMaxListed);
    for (std::size_t i = 0; i < shown; ++i) {
      if (i > 0) {
        listed += ", ";
      }
      listed += libraries[i];
    }
    if (libraries.size() > kMaxListed) {
      listed += " and " + std::to_string(libraries.size() - kMaxListed) + " more";
    }
    if (libraries.empty()) {
      listed = "no library target";
    }
    const std::string example = libraries.empty() ? "<target>" : libraries.front();
    const std::string help = "choose in mud.toml: " + std::string(name) +
                             " = { ..., targets = [\"" + example + "\"] }";
    return fail("`" + std::string(name) + "` does not export the target `" + wanted +
                    "`; it exports " + listed,
                help);
  }

  return configured;
}

} // namespace mud
