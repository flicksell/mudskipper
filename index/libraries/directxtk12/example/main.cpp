#include <windows.h>
#include <d3d12.h>
#include <GeometricPrimitive.h>

int main() {
    #pragma comment(lib, "d3d12.lib")
    DirectX::GeometricPrimitive::VertexCollection vertices;
    DirectX::GeometricPrimitive::IndexCollection indices;
    DirectX::GeometricPrimitive::CreateCube(vertices, indices);
    return indices.size() == 36 ? 0 : 1;
}
