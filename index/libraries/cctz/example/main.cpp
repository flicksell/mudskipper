#include <cctz/civil_time.h>
#include <cctz/time_zone.h>

int main() {
    auto when = cctz::convert(cctz::civil_second(2026, 12, 24), cctz::utc_time_zone());
    return cctz::format("%Y-%m-%d", when, cctz::utc_time_zone()) == "2026-12-24" ? 0 : 1;
}
