#include <string>
#include <tmxlite/Map.hpp>

int main() {
    tmx::Map map;
    return map.loadFromString(std::string("<nothing/>"), ".") ? 1 : 0;
}
