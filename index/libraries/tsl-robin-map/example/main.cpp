#include <string>
#include <tsl/robin_map.h>

int main() {
    tsl::robin_map<std::string, int> map;
    map["a"] = 1;
    return map.at("a") == 1 ? 0 : 1;
}
