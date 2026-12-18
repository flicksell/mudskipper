#include <tree_sitter/api.h>

int main() {
    TSParser *p = ts_parser_new();
    if (!p) return 1;
    ts_parser_delete(p);
    return 0;
}
