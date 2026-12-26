#include <fluidsynth.h>

int main() {
    return fluid_version_str() != nullptr && !fluid_is_soundfont("none.sf2") ? 0 : 1;
}
