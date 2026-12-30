#include "colours.hpp"

int main() {
    const Colour* green = Perfect_Hash::in_word_set("green", 5);
    return green && green->value == 2 && !Perfect_Hash::in_word_set("grey", 4) ? 0 : 1;
}
