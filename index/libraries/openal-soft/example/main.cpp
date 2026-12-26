#include <AL/alc.h>

int main() {
    return alcGetString(nullptr, ALC_NO_ERROR) != nullptr ? 0 : 1;
}
