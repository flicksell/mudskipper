#include <cstdlib>
#include <cstring>
#include <ini.h>

// The default target, libinih. INIReader is a library of its own (inih::INIReader), which a
// project names in `targets`.
int main() {
    int value = 0;
    auto handler = [](void *user, const char *, const char *name, const char *text) -> int {
        if (std::strcmp(name, "k") == 0) *static_cast<int *>(user) = std::atoi(text);
        return 1;
    };
    return ini_parse_string("[s]\nk=42\n", handler, &value) == 0 && value == 42 ? 0 : 1;
}
