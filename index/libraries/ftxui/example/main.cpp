#include <ftxui/dom/elements.hpp>
#include <ftxui/screen/screen.hpp>

int main() {
    auto document = ftxui::text("hi");
    auto screen = ftxui::Screen::Create(ftxui::Dimension::Fixed(4), ftxui::Dimension::Fixed(1));
    ftxui::Render(screen, document);
    return screen.ToString().find("hi") != std::string::npos ? 0 : 1;
}
