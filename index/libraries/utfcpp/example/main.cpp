#include <string>
#include <utf8.h>

int main() {
    std::string text;
    utf8::append(char32_t(0x20AC), text);
    return text.size() == 3 && utf8::is_valid(text) ? 0 : 1;
}
