#include <nfd.h>

int main() {
    NFD_ClearError();
    return NFD_GetError() == nullptr ? 0 : 1;
}
