#include <fast_float/fast_float.h>
#include <system_error>

int main() {
    const char s[] = "3.14";
    double v = 0.0;
    auto res = fast_float::from_chars(s, s + 4, v);
    return (res.ec == std::errc() && v > 3.1 && v < 3.2) ? 0 : 1;
}
