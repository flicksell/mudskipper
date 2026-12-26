#include <libxml/parser.h>

int main() {
    xmlInitParser();
    xmlCleanupParser();
    return 0;
}
