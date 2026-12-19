#include <tre/tre.h>

int main() {
    regex_t rx;
    if (tre_regcomp(&rx, "h.llo", REG_EXTENDED) != 0) return 1;
    int rc = tre_regexec(&rx, "hello", 0, nullptr, 0);
    tre_regfree(&rx);
    return rc == 0 ? 0 : 1;
}
