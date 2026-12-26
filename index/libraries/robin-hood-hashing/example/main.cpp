#include <string>
#include <robin_hood.h>

int main() {
    robin_hood::unordered_map<std::string, int> map;
    map["a"] = 1;
    return map.at("a") == 1 ? 0 : 1;
}
