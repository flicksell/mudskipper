#include <portaudio.h>

int main() {
    return Pa_GetVersion() > 0 && Pa_GetVersionText() != nullptr ? 0 : 1;
}
