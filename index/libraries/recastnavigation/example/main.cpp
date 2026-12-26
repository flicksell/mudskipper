#include <Recast.h>

int main() {
    rcHeightfield* hf = rcAllocHeightfield();
    if (!hf) return 1;
    rcFreeHeightField(hf);
    return 0;
}
