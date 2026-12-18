#include "doctest/doctest.h"

#include <ostream>

#include "util/names.hpp"

// The spellings the milestone 1 contracts use: cli.md (environment), generated-cmake.md,
// store.md and interception.md.
TEST_CASE("the dependency names are spelled as the contracts spell them") {
  CHECK(mud::names::env_registry == "MUD_REGISTRY");
  CHECK(mud::names::deps_file == "mud-deps.cmake");
  CHECK(mud::names::project_lock == "lock");
  CHECK(mud::names::entry_meta == ".mud-meta.json");
  CHECK(mud::names::hook_file_stem == "mud-hook");
  CHECK(mud::names::hook_dir_variable == "MUD_HOOK_DIR");
}
