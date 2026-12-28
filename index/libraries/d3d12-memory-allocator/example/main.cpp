#include <D3D12MemAlloc.h>

int main() {
    // A block that only counts: it needs no device, so it works on a machine without a graphics card.
    D3D12MA::VIRTUAL_BLOCK_DESC description{};
    description.Size = 1024;
    D3D12MA::VirtualBlock* block = nullptr;
    if (FAILED(D3D12MA::CreateVirtualBlock(&description, &block)) || block == nullptr) return 1;

    D3D12MA::VIRTUAL_ALLOCATION_DESC wanted{};
    wanted.Size = 256;
    D3D12MA::VirtualAllocation part{};
    const bool works = SUCCEEDED(block->Allocate(&wanted, &part, nullptr));
    block->Clear();
    block->Release();
    return works ? 0 : 1;
}
