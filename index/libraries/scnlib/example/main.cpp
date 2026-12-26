#include <scn/scan.h>

int main() {
    auto result = scn::scan<int, double>("42 1.5", "{} {}");
    return result && std::get<0>(result->values()) == 42 ? 0 : 1;
}
