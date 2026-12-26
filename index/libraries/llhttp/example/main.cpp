#include <llhttp.h>

int main() {
    llhttp_settings_t settings;
    llhttp_settings_init(&settings);
    llhttp_t parser;
    llhttp_init(&parser, HTTP_REQUEST, &settings);
    const char text[] = "GET / HTTP/1.1\r\n\r\n";
    return llhttp_execute(&parser, text, sizeof(text) - 1) == HPE_OK ? 0 : 1;
}
