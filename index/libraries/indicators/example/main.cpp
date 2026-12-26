#include <cstdint>
#include <indicators/progress_bar.hpp>

int main() {
    indicators::ProgressBar bar{indicators::option::BarWidth{10}, indicators::option::MaxProgress{2}};
    bar.tick();
    bar.tick();
    return bar.is_completed() ? 0 : 1;
}
