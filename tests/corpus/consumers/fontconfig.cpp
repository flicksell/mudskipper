#include <fontconfig/fontconfig.h>

int main() {
    return FcGetVersion() > 0 ? 0 : 1;
}
