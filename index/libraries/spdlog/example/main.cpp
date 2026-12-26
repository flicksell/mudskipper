#include <spdlog/spdlog.h>

int main() {
    spdlog::set_level(spdlog::level::off);
    spdlog::info("ok");
    return 0;
}
