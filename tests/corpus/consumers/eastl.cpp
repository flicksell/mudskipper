#include <EASTL/vector.h>

#include <cstddef>
#include <new>

// EASTL's default allocator calls these two; every program that uses it defines them.
void* operator new[](std::size_t size, const char*, int, unsigned, const char*, int) {
    return ::operator new[](size);
}

void* operator new[](std::size_t size, std::size_t, std::size_t, const char*, int, unsigned,
                     const char*, int) {
    return ::operator new[](size);
}

int main() {
    eastl::vector<int> numbers;
    numbers.push_back(1);
    numbers.push_back(2);
    return numbers.size() == 2 && numbers.back() == 2 ? 0 : 1;
}
