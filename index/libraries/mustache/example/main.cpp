#include <mustache.hpp>

int main() {
    kainjow::mustache::mustache page("Hello {{name}}!");
    return page.render({"name", "world"}) == "Hello world!" ? 0 : 1;
}
