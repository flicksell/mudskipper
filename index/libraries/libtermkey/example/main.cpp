extern "C" {
#include <termkey.h>
}

int main() {
    TermKey *tk = termkey_new_abstract("xterm", 0);
    if (!tk) return 1;
    termkey_destroy(tk);
    return 0;
}
