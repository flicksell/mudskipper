// A program with windows shows nothing in a terminal on Windows, so what it has to say goes into a file.
#include <core/log.hpp>
#include <platform/platform.hpp>
#include <render/image.hpp>

#include <filesystem>
#include <fstream>
#include <string>

int main(int count, char** arguments) {
  const auto folder = std::filesystem::path(arguments[0]).parent_path();
  std::ifstream in(folder / "assets" / "theme.txt");
  std::string theme = "no";
  in >> theme;
  std::ofstream out(count > 1 ? arguments[1] : "report.txt");
  out << core::version() << "\n"
      << "on " << platform::name() << "\n"
      << theme << " theme\n"
      << render::describe(render::draw(32, 32, {0, 0, 1})) << "\n";
  return out ? 0 : 1;
}
