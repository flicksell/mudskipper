#include <inja/inja.hpp>

int main() {
    nlohmann::json data = {{"name", "world"}};
    return inja::render("Hello {{ name }}!", data) == "Hello world!" ? 0 : 1;
}
