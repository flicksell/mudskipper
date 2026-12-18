// The decisions of the discovery loop: what one pass does with a request log, cycles, and
// recorded resolutions (interception.md, "The discovery loop").
#include "deps/plan.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "nlohmann/json.hpp"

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

bool answered(Request::Answer answer) {
  return answer == Request::Answer::store || answer == Request::Answer::system ||
         answer == Request::Answer::tool;
}

std::string describe(const Request& request) {
  if (request.kind == Request::Kind::fetch_content) {
    return "fetches " + ticked(request.name) + (request.url.empty() ? "" : " from " + request.url);
  }
  return "requires the CMake package " + ticked(request.name);
}

Error unmapped_error(std::string_view self, const Request& request) {
  std::string help;
  if (request.kind == Request::Kind::fetch_content) {
    const std::string url = request.url.empty() ? "<url>" : request.url;
    help = "declare it in [dependencies] (" + lower(request.name) + " = { git = \"" + url +
           "\" }), switch the feature off with `options`, or pin it for " + ticked(self) +
           " with `vendor`";
  } else {
    help = "declare it in [dependencies] with its source and find = [\"" + request.name +
           "\"], or switch the feature off with `options`";
  }
  return Error{ticked(self) + " " + describe(request) +
                   ", which is neither a dependency nor in the index",
               help, exit_failure};
}

Error rejected_error(std::string_view self, const Lookup& lookup) {
  const Request& request = lookup.request;
  std::string what = ticked(request.name);
  if (!request.version.empty()) {
    what += " version " + request.version;
  }
  for (std::size_t i = 0; i < request.components.size(); ++i) {
    what += (i == 0 ? " with components " : ", ") + request.components[i];
  }
  const std::string copy = lookup.package ? "the built " + ticked(*lookup.package)
                                          : "the store's copy";
  return Error{ticked(self) + " requires " + what + ", which " + copy + " does not satisfy",
               "mud builds one version of each package; switch the feature off with `options` "
               "if it needs another version or components it lacks",
               exit_failure};
}

const char* answer_text(Request::Answer answer) {
  switch (answer) {
  case Request::Answer::store: return "store";
  case Request::Answer::store_rejected: return "store-rejected";
  case Request::Answer::system: return "system";
  case Request::Answer::tool: return "tool";
  case Request::Answer::not_found: break;
  }
  return "not-found";
}

std::optional<Request::Answer> answer_from(std::string_view text) {
  for (Request::Answer answer :
       {Request::Answer::store, Request::Answer::store_rejected, Request::Answer::system,
        Request::Answer::tool, Request::Answer::not_found}) {
    if (text == answer_text(answer)) {
      return answer;
    }
  }
  return std::nullopt;
}

} // namespace

std::optional<std::string> package_for(const Request& request, std::string_view url_key,
                                       const NameMap& map) {
  if (request.kind == Request::Kind::fetch_content && !url_key.empty()) {
    const auto it = map.by_url.find(std::string(url_key));
    if (it == map.by_url.end()) {
      return std::nullopt; // never by name: that could substitute a different project
    }
    return it->second;
  }
  const auto it = map.by_find.find(lower(request.name));
  if (it == map.by_find.end()) {
    return std::nullopt;
  }
  return it->second;
}

Result<PassDecision> decide_pass(const PassInput& input) {
  PassDecision decision;
  std::set<std::string> added;
  std::set<std::string> not_found;
  bool required_failed = false;
  const auto in_stack = [&](const std::string& package) {
    return std::find(input.stack.begin(), input.stack.end(), package) != input.stack.end();
  };

  for (const Lookup& lookup : input.lookups) {
    const Request& request = lookup.request;
    RecordedLookup record{request.kind == Request::Kind::fetch_content,
                          request.name,
                          lookup.url_key,
                          request.required,
                          request.answer,
                          lookup.package,
                          "refused"};
    if (request.required && !request.found) {
      required_failed = true;
    }
    if (answered(request.answer)) {
      record.decision = "answered";
      decision.record.push_back(std::move(record));
      continue;
    }
    if (request.answer == Request::Answer::store_rejected) {
      if (request.required) {
        return std::unexpected(rejected_error(input.self, lookup));
      }
      not_found.insert(request.name);
      decision.record.push_back(std::move(record));
      continue;
    }
    const std::optional<std::string>& package = lookup.package;
    if (package && (*package == input.self || input.deps.contains(*package) ||
                    added.contains(*package))) {
      record.decision = "skipped";
      decision.record.push_back(std::move(record));
      continue;
    }
    if (request.required) {
      if (!package) {
        return std::unexpected(unmapped_error(input.self, request));
      }
      if (in_stack(*package)) {
        std::string cycle;
        for (auto it = std::find(input.stack.begin(), input.stack.end(), *package);
             it != input.stack.end(); ++it) {
          cycle += ticked(*it) + " -> ";
        }
        cycle += ticked(input.self) + " -> " + ticked(*package);
        return fail("dependency cycle: " + cycle,
                    "switch the lookup of " + ticked(request.name) + " in " +
                        ticked(input.self) + " off with `options`");
      }
    } else if (!package || !input.roots.contains(*package)) {
      not_found.insert(request.name);
      decision.record.push_back(std::move(record));
      continue;
    } else if (in_stack(*package)) {
      not_found.insert(request.name);
      decision.cut = true;
      decision.warnings.push_back(ticked(input.self) + " is built without " + ticked(*package) +
                                  ", which it looks up as " + ticked(request.name) +
                                  ": the two depend on each other");
      decision.record.push_back(std::move(record));
      continue;
    }
    added.insert(*package);
    decision.added.push_back(
        Addition{*package, request.name, request.kind == Request::Kind::fetch_content, false});
    record.decision = "added";
    decision.record.push_back(std::move(record));
  }

  if (input.configure_failed && decision.added.empty()) {
    if (!required_failed) {
      for (std::size_t i = input.lookups.size(); i-- > 0;) {
        const Lookup& lookup = input.lookups[i];
        const Request& request = lookup.request;
        if (request.required || request.answer != Request::Answer::not_found ||
            !lookup.package || *lookup.package == input.self ||
            input.deps.contains(*lookup.package) || in_stack(*lookup.package)) {
          continue;
        }
        decision.added.push_back(Addition{*lookup.package, request.name,
                                          request.kind == Request::Kind::fetch_content, true});
        decision.record[i].decision = "promoted";
        decision.warnings.push_back(
            "guessing that " + ticked(input.self) + " needs " + ticked(*lookup.package) +
            ": its configure failed after an optional lookup of " + ticked(request.name));
        break;
      }
    }
    decision.configure_error = decision.added.empty();
  }

  for (const Addition& addition : decision.added) {
    if (addition.promoted) {
      not_found.erase(addition.lookup);
    }
  }
  decision.optional_not_found.assign(not_found.begin(), not_found.end());
  return decision;
}

std::vector<std::string>
not_offered_warnings(const std::map<std::string, std::vector<RecordedLookup>>& lookups,
                     const std::set<std::string>& graph, const std::set<std::string>& roots) {
  std::vector<std::string> warnings;
  for (const auto& [self, records] : lookups) {
    std::set<std::string> warned;
    for (const RecordedLookup& record : records) {
      if (record.required || record.decision != "refused" || !record.package ||
          *record.package == self || roots.contains(*record.package) ||
          !graph.contains(*record.package) || !warned.insert(*record.package).second) {
        continue;
      }
      const std::string& package = *record.package;
      warnings.push_back(ticked(self) + " looked for " + ticked(record.name) +
                         " and was not given " + ticked(package) +
                         ", which is built only because another package requires it; add " +
                         ticked(package) + " to [dependencies] to build " + ticked(self) +
                         " with it");
    }
  }
  return warnings;
}

bool resolution_valid(const Resolution& resolution, const NameMap& map,
                      const std::set<std::string>& roots) {
  for (const RecordedLookup& lookup : resolution.lookups) {
    if (lookup.answer == Request::Answer::system || lookup.answer == Request::Answer::tool) {
      continue;
    }
    Request request;
    request.kind = lookup.fetch_content ? Request::Kind::fetch_content
                                        : Request::Kind::find_package;
    request.name = lookup.name;
    if (package_for(request, lookup.url_key, map) != lookup.package) {
      return false;
    }
    if (lookup.required || lookup.answer != Request::Answer::not_found || !lookup.package) {
      continue;
    }
    const bool root = roots.contains(*lookup.package);
    if ((lookup.decision == "refused" && root) || (lookup.decision == "added" && !root)) {
      return false;
    }
  }
  return true;
}

std::string resolutions_json(const std::vector<Resolution>& resolutions) {
  nlohmann::json out = nlohmann::json::array();
  for (const Resolution& resolution : resolutions) {
    nlohmann::json lookups = nlohmann::json::array();
    for (const RecordedLookup& lookup : resolution.lookups) {
      lookups.push_back({
          {"kind", lookup.fetch_content ? "FetchContent" : "find_package"},
          {"name", lookup.name},
          {"url", lookup.url_key},
          {"required", lookup.required},
          {"answer", answer_text(lookup.answer)},
          {"package", lookup.package ? nlohmann::json(*lookup.package) : nlohmann::json()},
          {"decision", lookup.decision},
      });
    }
    out.push_back({{"deps", resolution.deps}, {"lookups", std::move(lookups)}});
  }
  return out.dump(1) + "\n";
}

std::vector<Resolution> parse_resolutions(std::string_view json_text) {
  const nlohmann::json json = nlohmann::json::parse(json_text, nullptr, false);
  if (!json.is_array()) {
    return {};
  }
  std::vector<Resolution> resolutions;
  try {
    for (const nlohmann::json& item : json) {
      Resolution resolution;
      resolution.deps = item.at("deps").get<std::vector<std::string>>();
      for (const nlohmann::json& entry : item.at("lookups")) {
        RecordedLookup lookup;
        const std::string kind = entry.at("kind").get<std::string>();
        if (kind != "FetchContent" && kind != "find_package") {
          return {};
        }
        lookup.fetch_content = kind == "FetchContent";
        lookup.name = entry.at("name").get<std::string>();
        lookup.url_key = entry.at("url").get<std::string>();
        lookup.required = entry.at("required").get<bool>();
        const auto answer = answer_from(entry.at("answer").get<std::string>());
        if (!answer) {
          return {};
        }
        lookup.answer = *answer;
        if (!entry.at("package").is_null()) {
          lookup.package = entry.at("package").get<std::string>();
        }
        lookup.decision = entry.at("decision").get<std::string>();
        resolution.lookups.push_back(std::move(lookup));
      }
      resolutions.push_back(std::move(resolution));
    }
  } catch (const nlohmann::json::exception&) {
    return {};
  }
  return resolutions;
}

void add_resolution(std::vector<Resolution>& resolutions, Resolution resolution) {
  std::sort(resolution.deps.begin(), resolution.deps.end());
  // The same lookup decided the same way in several passes is kept once.
  std::vector<RecordedLookup> unique;
  for (RecordedLookup& lookup : resolution.lookups) {
    if (std::find(unique.begin(), unique.end(), lookup) == unique.end()) {
      unique.push_back(std::move(lookup));
    }
  }
  resolution.lookups = std::move(unique);
  const auto same = std::find_if(resolutions.begin(), resolutions.end(),
                                 [&](const Resolution& r) { return r.deps == resolution.deps; });
  if (same != resolutions.end()) {
    *same = std::move(resolution);
  } else {
    resolutions.push_back(std::move(resolution));
  }
}

} // namespace mud::deps
