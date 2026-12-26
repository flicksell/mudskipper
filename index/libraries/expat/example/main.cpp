#include <expat.h>

int main() {
    return XML_ExpatVersion() != nullptr ? 0 : 1;
}
