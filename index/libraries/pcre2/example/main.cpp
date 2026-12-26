#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>

int main() {
    char buf[64]{};
    return pcre2_config(PCRE2_CONFIG_VERSION, buf) > 0 ? 0 : 1;
}
