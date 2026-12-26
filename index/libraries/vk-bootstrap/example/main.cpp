#include <VkBootstrap.h>

int main() {
    auto system = vkb::SystemInfo::get_system_info();
    return system.has_value() || !system.error().message().empty() ? 0 : 1;
}
