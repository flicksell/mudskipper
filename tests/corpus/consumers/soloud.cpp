#include <soloud.h>

int main() {
    SoLoud::Soloud soloud;
    return soloud.getVersion() == SOLOUD_VERSION ? 0 : 1;
}
