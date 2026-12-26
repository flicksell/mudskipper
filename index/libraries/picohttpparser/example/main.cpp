#include <picohttpparser.h>

int main() {
    const char text[] = "GET / HTTP/1.1\r\n\r\n";
    const char *method, *path;
    size_t method_size, path_size, count = 4;
    int minor;
    struct phr_header headers[4];
    int used = phr_parse_request(text, sizeof(text) - 1, &method, &method_size, &path, &path_size, &minor, headers, &count, 0);
    return used == int(sizeof(text) - 1) && path_size == 1 ? 0 : 1;
}
