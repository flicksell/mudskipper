#include <string>
#include <ankerl/unordered_dense.h>

int main() {
    ankerl::unordered_dense::map<std::string, int> map;
    map["a"] = 1;
    return map.at("a") == 1 ? 0 : 1;
}
