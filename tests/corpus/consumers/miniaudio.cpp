#include <miniaudio.h>

int main() {
    return ma_version_string() != nullptr ? 0 : 1;
}
