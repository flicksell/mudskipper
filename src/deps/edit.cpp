// Helpers for `mud add`, `mud remove` and `mud update`: manifest edits, dependency error
// qualification, and lockfile change descriptions.
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "deps/deps.hpp"
#include "deps/plan.hpp"
#include "lockfile/lockfile.hpp"
#include "manifest/manifest.hpp"
#include "spec/spec.hpp"
#include "util/result.hpp"

namespace mud::deps {
namespace {

std::string short_pin_detail(const LockedPackage& package) {
  if (package.source.kind == Pin::Kind::git && !package.source.commit.empty()) {
    return package.source.commit.substr(0, 10);
  }
  if (package.source.kind == Pin::Kind::url && !package.source.sha256.empty()) {
    return package.source.sha256.substr(0, 10);
  }
  return package.source.url;
}

} // namespace

Result<std::string> edit_with_dependency(std::string_view toml_text, const ManifestDep& entry) {
  Dependency dep;
  dep.name = entry.name;
  dep.profiles = entry.profiles;
  if (!entry.source) {
    dep.version = entry.version;
  } else if (entry.source->kind == Pin::Kind::git) {
    GitSource git;
    git.url = entry.source->url;
    if (entry.source->ref_kind == "tag") {
      git.tag = entry.source->ref;
    } else if (entry.source->ref_kind == "branch") {
      git.branch = entry.source->ref;
    } else if (entry.source->ref_kind == "rev") {
      git.rev = entry.source->ref;
    }
    dep.source = std::move(git);
  } else if (entry.source->kind == Pin::Kind::path) {
    dep.source = PathSource{entry.source->url};
  } else {
    UrlSource url;
    url.url = entry.source->url;
    url.sha256 = entry.source->sha256;
    dep.source = std::move(url);
  }
  return with_dependency(toml_text, entry.dev, dep);
}

Result<std::string> edit_without_dependency(std::string_view toml_text, std::string_view name) {
  return without_dependency(toml_text, name);
}

Error qualify_dep_error(std::string_view name, Error error) {
  const std::string tag = "`" + std::string(name) + "`";
  if (error.message.find(tag) == std::string::npos) {
    error.message = tag + ": " + error.message;
  }
  return error;
}

std::vector<Updated> describe_lock_updates(const Lockfile& before, const Lockfile& after) {
  std::set<std::string> names;
  for (const LockedPackage& package : before.packages) {
    names.insert(package.name);
  }
  for (const LockedPackage& package : after.packages) {
    names.insert(package.name);
  }
  std::vector<Updated> changes;
  for (const std::string& name : names) {
    const LockedPackage* old = find_locked(before, name);
    const LockedPackage* now = find_locked(after, name);
    if (old != nullptr && now != nullptr && *old == *now) {
      continue;
    }
    if (old == nullptr) {
      changes.push_back(Updated{name, {}, label(*now)});
      continue;
    }
    if (now == nullptr) {
      changes.push_back(Updated{name, label(*old), {}});
      continue;
    }
    std::string before_label = label(*old);
    std::string after_label = label(*now);
    if (before_label == after_label) {
      const std::string old_detail = short_pin_detail(*old);
      const std::string now_detail = short_pin_detail(*now);
      if (old_detail != now_detail) {
        before_label = name + " " + old_detail;
        after_label = name + " " + now_detail;
      } else if (old->source.url != now->source.url) {
        before_label = name + " " + old->source.url;
        after_label = name + " " + now->source.url;
      }
    } else {
      if (before_label == name) {
        before_label = name + " " + short_pin_detail(*old);
      }
      if (after_label == name) {
        after_label = name + " " + short_pin_detail(*now);
      }
    }
    changes.push_back(Updated{name, std::move(before_label), std::move(after_label)});
  }
  return changes;
}

} // namespace mud::deps
