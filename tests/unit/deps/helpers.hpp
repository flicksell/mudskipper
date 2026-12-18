// Builders shared by the deps tests.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "deps/plan.hpp"

namespace deps_test {

inline const std::string commit_a = "208219daff58f2a7438f6931cc2ddc358acf33ef";
inline const std::string commit_b = "4f1c2ab3d05e6f7a8b9c0d1e2f3a4b5c6d7e8f90";
inline const std::string hash_a =
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
inline const std::string hash_b =
    "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";

inline mud::Pin git(std::string url, std::string ref_kind = {}, std::string ref = {},
                    std::string commit = {}) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::git;
  pin.url = std::move(url);
  pin.ref_kind = std::move(ref_kind);
  pin.ref = std::move(ref);
  pin.commit = std::move(commit);
  return pin;
}

inline mud::Pin archive(std::string url, std::string sha256) {
  mud::Pin pin;
  pin.kind = mud::Pin::Kind::url;
  pin.url = std::move(url);
  pin.sha256 = std::move(sha256);
  return pin;
}

inline mud::IndexEntry index_entry(std::string name, std::string version,
                                   std::vector<std::string> find = {}) {
  mud::IndexEntry entry;
  entry.name = name;
  entry.version = std::move(version);
  entry.source = git("https://example.com/" + name, "tag", entry.version, commit_a);
  entry.settings.find = std::move(find);
  return entry;
}

inline mud::deps::ManifestDep from_index(std::string name, std::string version = "*",
                                         bool dev = false) {
  mud::deps::ManifestDep dep;
  dep.name = std::move(name);
  dep.version = std::move(version);
  dep.dev = dev;
  return dep;
}

inline mud::deps::ManifestDep with_source(std::string name, mud::Pin source, bool dev = false) {
  mud::deps::ManifestDep dep;
  dep.name = std::move(name);
  dep.source = std::move(source);
  dep.dev = dev;
  return dep;
}

inline mud::LockedPackage locked(std::string name, std::string version, mud::Pin source) {
  return mud::LockedPackage{std::move(name), std::move(version), std::move(source)};
}

} // namespace deps_test
