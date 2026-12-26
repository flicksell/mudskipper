#include <linenoise.h>

int main() {
    return linenoiseHistorySetMaxLen(10) == 1 && linenoiseHistoryAdd("hello") == 1 ? 0 : 1;
}
