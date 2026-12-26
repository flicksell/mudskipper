#include <vector>
#include <rfl.hpp>
#include <rfl/json.hpp>

int main() {
    auto list = rfl::json::read<std::vector<int>>("[1,2,3]");
    return list && rfl::json::write(*list) == "[1,2,3]" ? 0 : 1;
}
