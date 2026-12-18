// Default-target selection rule. See docs/contracts/interception.md, "Default targets".
#include "inspect/inspect.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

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

  // Clause 4: otherwise none.
  return DefaultTargets{{}, DefaultRule::none};
}

} // namespace mud
