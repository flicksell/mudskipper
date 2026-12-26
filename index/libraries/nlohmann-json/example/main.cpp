#include <nlohmann/json.hpp>

int main() {
    nlohmann::json j = {{"ok", true}};
    return j["ok"].get<bool>() ? 0 : 1;
}
