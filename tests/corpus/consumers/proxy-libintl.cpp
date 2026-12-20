#include <cstring>
#include <libintl.h>

int main() {
    const char *s = gettext("ok");
    return s != nullptr && std::strcmp(s, "ok") == 0 ? 0 : 1;
}
