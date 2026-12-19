#include <string>

#include <utf8.h>

int main() {
    const std::string text = "h\xc3\xa9llo";
    return utf8::distance(text.begin(), text.end()) == 5 ? 0 : 1;
}
