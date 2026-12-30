#include <cstring>
#include <dxc/dxcapi.h>

#include "dxil.h"
#include "spirv.h"

int main() {
    if (std::memcmp(dxil, "DXBC", 4) != 0) return 1;
    if (std::memcmp(spirv, "\x03\x02\x23\x07", 4) != 0) return 2;
    IDxcVersionInfo* info = nullptr;
    if (FAILED(DxcCreateInstance(CLSID_DxcCompiler, __uuidof(IDxcVersionInfo), reinterpret_cast<void**>(&info)))) return 3;
    UINT32 major = 0, minor = 0;
    const bool known = SUCCEEDED(info->GetVersion(&major, &minor));
    info->Release();
    return known && major == 1 ? 0 : 4;
}
