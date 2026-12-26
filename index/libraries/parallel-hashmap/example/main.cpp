#include <string>
#include <parallel_hashmap/phmap.h>

int main() {
    phmap::parallel_flat_hash_map<std::string, int> map;
    map["a"] = 1;
    return map.at("a") == 1 ? 0 : 1;
}
