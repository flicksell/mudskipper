#include <string>
#include <zpp_bits.h>

int main() {
    auto [data, in, out] = zpp::bits::data_in_out();
    out(std::string("hello"), 7).or_throw();
    std::string text;
    int number = 0;
    in(text, number).or_throw();
    return text == "hello" && number == 7 ? 0 : 1;
}
