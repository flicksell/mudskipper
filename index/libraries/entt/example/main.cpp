#include <entt/entt.hpp>

int main() {
    entt::registry registry;
    auto entity = registry.create();
    registry.emplace<int>(entity, 42);
    return registry.get<int>(entity) == 42 ? 0 : 1;
}
