// Internal to deps: reads and edits manifest dependencies through ManifestDep.
//
// Written against the milestone 1 shape of manifest's `Dependency` (an optional source,
// `version`, `settings`) and its `with_dependency` / `without_dependency`. They are templates
// only so that this module also compiles against the milestone 0 header while the manifest
// change is in flight; once it has landed the `else` branches go and these become plain
// functions.
#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

#include "deps/plan.hpp"
#include "manifest/manifest.hpp"
#include "util/result.hpp"

namespace mud::deps {

template <class Source>
void take_source(ManifestDep& out, const Source& source) {
  if constexpr (std::is_same_v<Source, GitSource>) {
    Pin pin;
    pin.kind = Pin::Kind::git;
    pin.url = source.url;
    if (!source.tag.empty()) {
      pin.ref_kind = "tag";
      pin.ref = source.tag;
    } else if (!source.branch.empty()) {
      pin.ref_kind = "branch";
      pin.ref = source.branch;
    } else if (!source.rev.empty()) {
      pin.ref_kind = "rev";
      pin.ref = source.rev;
    }
    out.source = std::move(pin);
  } else if constexpr (std::is_same_v<Source, UrlSource>) {
    Pin pin;
    pin.kind = Pin::Kind::url;
    pin.url = source.url;
    pin.sha256 = source.sha256;
    out.source = std::move(pin);
  }
  // A path source is rejected by the manifest from milestone 1 on.
}

template <class Dep>
ManifestDep to_manifest_dep(const Dep& dep, bool dev) {
  ManifestDep out;
  out.name = dep.name;
  out.dev = dev;
  const auto take = [&out](const auto& source) { take_source(out, source); };
  if constexpr (requires { dep.settings; dep.version; }) {
    out.version = dep.version;
    out.settings = dep.settings;
    if (dep.source) {
      std::visit(take, *dep.source);
    }
  } else {
    std::visit(take, dep.source);
    for (const auto& [key, value] : dep.options) {
      if (const bool* flag = std::get_if<bool>(&value)) {
        out.settings.options[key] = *flag ? "ON" : "OFF";
      } else if (const std::int64_t* number = std::get_if<std::int64_t>(&value)) {
        out.settings.options[key] = std::to_string(*number);
      } else {
        out.settings.options[key] = std::get<std::string>(value);
      }
    }
    out.settings.targets = dep.targets;
    out.settings.cpp = dep.cpp;
  }
  return out;
}

// Both tables, sorted by name.
template <class M>
std::vector<ManifestDep> manifest_deps(const M& manifest) {
  std::vector<ManifestDep> out;
  for (const auto& dep : manifest.dependencies) {
    out.push_back(to_manifest_dep(dep, false));
  }
  for (const auto& dep : manifest.dev_dependencies) {
    out.push_back(to_manifest_dep(dep, true));
  }
  std::sort(out.begin(), out.end(),
            [](const ManifestDep& a, const ManifestDep& b) { return a.name < b.name; });
  return out;
}

// The manifest text with `entry` added to its table (cli.md, `mud add`).
template <class Dep = Dependency>
Result<std::string> manifest_with(std::string_view text, const ManifestDep& entry) {
  if constexpr (requires(Dep d) {
                  d.settings;
                  d.version;
                  with_dependency(std::string_view(), true, d);
                }) {
    Dep dep;
    dep.name = entry.name;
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
      dep.source = git;
    } else {
      UrlSource url;
      url.url = entry.source->url;
      url.sha256 = entry.source->sha256;
      dep.source = url;
    }
    return with_dependency(text, entry.dev, dep);
  } else {
    return fail("this build of mud cannot add a line to mud.toml");
  }
}

// The manifest text with the entry `name` removed (cli.md, `mud remove`).
template <class Text = std::string_view>
Result<std::string> manifest_without(Text text, std::string_view name) {
  if constexpr (requires { without_dependency(text, name); }) {
    return without_dependency(text, name);
  } else {
    return fail("this build of mud cannot remove a line from mud.toml");
  }
}

} // namespace mud::deps
