#include <soil2/SOIL2.h>

int main() {
    return SOIL_last_result() != nullptr ? 0 : 1;
}
