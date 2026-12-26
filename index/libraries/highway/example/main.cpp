#include <hwy/aligned_allocator.h>
#include <hwy/highway.h>

int main() {
    auto data = hwy::AllocateAligned<float>(16);
    return data != nullptr && hwy::IsAligned(data.get()) && hwy::SupportedTargets() != 0 ? 0 : 1;
}
