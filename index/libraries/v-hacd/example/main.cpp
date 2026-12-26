#define ENABLE_VHACD_IMPLEMENTATION 1
#include <VHACD.h>

int main() {
    VHACD::IVHACD* splitter = VHACD::CreateVHACD();
    bool ok = splitter->GetNConvexHulls() == 0;
    splitter->Release();
    return ok ? 0 : 1;
}
