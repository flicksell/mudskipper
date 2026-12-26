#include <cstdio>
#include <readline/readline.h>

int main() {
    return rl_library_version != nullptr ? 0 : 1;
}
