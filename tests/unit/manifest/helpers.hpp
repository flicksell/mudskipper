// Shared by the manifest unit tests.
#pragma once
#include <string>
#include <string_view>

#include "doctest/doctest.h"

#include "manifest/manifest.hpp"

namespace manifest_test {

// A valid [package] on lines 1 to 3, for tests about the other tables.
inline const std::string package = "[package]\nname = \"game\"\nversion = \"0.1.0\"\n";

inline mud::Manifest parse_ok(std::string_view text) {
  auto result = mud::parse_manifest(text, "mud.toml");
  REQUIRE_MESSAGE(result.has_value(), (result ? std::string() : result.error().message));
  return *result;
}

// Every manifest error exits with the usage code, names the file and is one line.
inline mud::Error parse_error(std::string_view text) {
  auto result = mud::parse_manifest(text, "mud.toml");
  REQUIRE_FALSE(result.has_value());
  CHECK(result.error().exit_code == mud::exit_usage);
  CHECK(result.error().message.starts_with("mud.toml"));
  CHECK(result.error().message.find('\n') == std::string::npos);
  return result.error();
}

inline std::string message(std::string_view text) { return parse_error(text).message; }

inline bool has(const std::string& text, std::string_view part) {
  return text.find(part) != std::string::npos;
}

} // namespace manifest_test
