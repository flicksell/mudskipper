#include "doctest/doctest.h"

#include <string>

#include "util/names.hpp"
#include "util/update.hpp"

TEST_CASE("how_to_update: the command of the package manager whose folder the program is in") {
  using mud::how_to_update;
  CHECK(how_to_update("/opt/homebrew/Cellar/mud/0.1.0/bin/mud") == "brew upgrade mud");
  CHECK(how_to_update("/home/linuxbrew/.linuxbrew/Cellar/mud/0.1.0/bin/mud") == "brew upgrade mud");
  CHECK(how_to_update("C:/Users/me/scoop/apps/mud/0.1.0/mud.exe") == "scoop update mud");
  CHECK(how_to_update("C:/ProgramData/Scoop/apps/mud/current/mud.exe") == "scoop update mud");
  // The script's folder is anybody's, and another program's is not mud's.
  for (const char* other : {"/home/me/.local/bin/mud", "/opt/homebrew/Cellar/other/1/bin/mud", ""}) {
    CHECK(how_to_update(other) == std::string(mud::names::releases));
  }
}
