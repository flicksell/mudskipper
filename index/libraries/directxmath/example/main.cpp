#include <DirectXMath.h>

int main() {
    DirectX::XMVECTOR v = DirectX::XMVectorSet(3.0f, 4.0f, 0.0f, 0.0f);
    return DirectX::XMVectorGetX(DirectX::XMVector3Length(v)) == 5.0f ? 0 : 1;
}
