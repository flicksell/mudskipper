#include <openxr/openxr.h>

int main() {
    uint32_t count = 0;
    return xrEnumerateApiLayerProperties(0, &count, nullptr) == XR_SUCCESS ? 0 : 1;
}
