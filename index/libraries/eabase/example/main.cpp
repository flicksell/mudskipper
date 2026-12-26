#include <EABase/eabase.h>

int main() {
    return sizeof(int64_t) * EA_PLATFORM_PTR_SIZE == 64 ? 0 : 1;
}
