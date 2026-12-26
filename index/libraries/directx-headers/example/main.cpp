#include <directx/d3dx12.h>

int main() {
    CD3DX12_HEAP_PROPERTIES heap(D3D12_HEAP_TYPE_UPLOAD);
    return heap.Type == D3D12_HEAP_TYPE_UPLOAD ? 0 : 1;
}
