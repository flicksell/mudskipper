#include <windows.h>
#include <DirectXTex.h>

int main() {
    return DirectX::BitsPerPixel(DXGI_FORMAT_R8G8B8A8_UNORM) == 32 ? 0 : 1;
}
