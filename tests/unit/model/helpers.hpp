// Shared by the model unit tests.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "doctest/doctest.h"

#include "model/package.hpp"

namespace model_test {

using Strings = std::vector<std::string>;

// The manifest of package "game" 0.1.0, followed by `rest`.
inline mud::Manifest manifest(std::string_view rest = "") {
  const std::string text = "[package]\nname = \"game\"\nversion = \"0.1.0\"\n" + std::string(rest);
  auto result = mud::parse_manifest(text, "mud.toml");
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  return *result;
}

inline mud::Package resolve_ok(const mud::Manifest& from, const Strings& files) {
  auto result = mud::resolve_package(from, files);
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  return *result;
}
inline mud::Package resolve_ok(const Strings& files) { return resolve_ok(manifest(), files); }

// Every error of the model exits with the usage code and is one line.
inline mud::Error resolve_error(const mud::Manifest& from, const Strings& files) {
  auto result = mud::resolve_package(from, files);
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().exit_code == mud::exit_usage);
  CHECK(result.error().message.find('\n') == std::string::npos);
  return result.error();
}
inline mud::Error resolve_error(const Strings& files) { return resolve_error(manifest(), files); }

inline Strings names(const std::vector<mud::Target>& targets) {
  Strings out;
  for (const mud::Target& target : targets) out.push_back(target.name);
  return out;
}

} // namespace model_test
