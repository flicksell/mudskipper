#include <windows.h>
#include <d3d11.h>
#include <GeometricPrimitive.h>

int main() {
    DirectX::GeometricPrimitive::VertexCollection vertices;
    DirectX::GeometricPrimitive::IndexCollection indices;
    DirectX::GeometricPrimitive::CreateCube(vertices, indices);
    return indices.size() == 36 ? 0 : 1;
}
