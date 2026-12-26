#include <utstring.h>
#include <cstring>

int main() {
    UT_string text;
    utstring_init(&text);
    utstring_printf(&text, "%s", "hello");
    int ok = std::strcmp(utstring_body(&text), "hello") == 0;
    utstring_done(&text);
    return ok ? 0 : 1;
}
