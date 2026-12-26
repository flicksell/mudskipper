#include <sstream>
#include <date/date.h>
#include <date/tz.h>

int main() {
    using namespace date::literals;
    std::ostringstream out;
    out << date::sys_days{2026_y / date::December / 24};
    #ifdef _WIN32
    date::set_install("tzdata");
    #else
    if (date::zoned_seconds{}.get_time_zone() == nullptr) return 1;
    #endif
    return out.str() == "2026-12-24" ? 0 : 1;
}
