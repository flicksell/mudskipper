#include <string>
#include <nonstd/expected.hpp>

int main() {
    nonstd::expected<int, std::string> bad = nonstd::make_unexpected("no");
    return !bad && bad.error() == "no" ? 0 : 1;
}
