// A program with windows, and what goes beside a program when it is installed: generated-cmake.md, "A
// program with windows"; install.md.
#include <string>

#include "doctest/doctest.h"
#include "gen/gen.hpp"
#include "gen/install.hpp"

namespace {

bool contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

mud::Package package_of(const std::string& bin) {
  const auto manifest = mud::parse_manifest(
      "[package]\nname = \"my_game\"\nversion = \"1.2.0-rc.1\"\n" + bin, "mud.toml", "macos");
  REQUIRE_MESSAGE(manifest.has_value(), (manifest ? std::string() : manifest.error().message));
  const auto package = mud::resolve_package(*manifest, {"src/main.cpp", "src/ed.cpp"}, "macos");
  REQUIRE_MESSAGE(package.has_value(), (package ? std::string() : package.error().message));
  return *package;
}

} // namespace

TEST_CASE("gen: a program with windows") {
  mud::Package package = package_of(
      "[[bin]]\nname = \"my_game\"\nmain = \"src/main.cpp\"\ngui = true\n"
      "[bin.macos]\nfiles = [\"art/game.icns\"]\n"
      "[[bin]]\nname = \"Ed\"\nmain = \"src/ed.cpp\"\n");
  const mud::Generated generated = mud::generate(package);
  const std::string text = generated.files.at("CMakeLists.txt");
  CAPTURE(text);
  CHECK(contains(text, R"(set_target_properties(bin_my_game PROPERTIES
  WIN32_EXECUTABLE ON
  MACOSX_BUNDLE ON
  MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_LIST_DIR}/mud-Info.plist.in"
  MACOSX_BUNDLE_BUNDLE_NAME "my_game"
  MACOSX_BUNDLE_GUI_IDENTIFIER "local.my-game"
  MACOSX_BUNDLE_BUNDLE_VERSION "1.2.0"
  MACOSX_BUNDLE_SHORT_VERSION_STRING "1.2.0"
  MACOSX_BUNDLE_ICON_FILE "game.icns")
)"));
  CHECK(contains(text, "  target_link_options(bin_my_game PRIVATE \"LINKER:/ENTRY:mainCRTStartup\")\n"));
  CHECK_FALSE(contains(text, "set_target_properties(bin_Ed PROPERTIES\n"));
  CHECK(contains(generated.files.at("mud-Info.plist.in"), "<key>NSHighResolutionCapable</key>"));

  package.executables[1].windows_entry.clear(); // it has a WinMain
  CHECK_FALSE(contains(mud::generate(package).files.at("CMakeLists.txt"), "/ENTRY"));
}

TEST_CASE("gen: without `gui` nothing of it is written") {
  const mud::Generated generated = mud::generate(package_of(""));
  CHECK_FALSE(generated.files.contains("mud-Info.plist.in"));
  CHECK_FALSE(contains(generated.files.at("CMakeLists.txt"), "BUNDLE"));
}

TEST_CASE("install: files go beside the program, each with the program it belongs to") {
  mud::InstallData data;
  data.beside = {{{"art/a$b.png", "bin/art"}, "bin_my_game"}};
  const std::string text = mud::install_text(package_of(""), data);
  CHECK(contains(text, "\n_mud_install_beside(bin_my_game \"${MUD_PROJECT_DIR}/art/a\\$b.png\" \"bin/art\")\n"));
  CHECK(contains(text, "set(_mud_gui \"\")\n"));
}
