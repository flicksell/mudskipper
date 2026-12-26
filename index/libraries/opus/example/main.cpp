#include <opus.h>

int main() {
    return opus_get_version_string() != nullptr ? 0 : 1;
}
