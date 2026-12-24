#include <lexy/action/match.hpp>
#include <lexy/dsl.hpp>
#include <lexy/input/string_input.hpp>

struct Number {
    static constexpr auto rule = lexy::dsl::digits<> + lexy::dsl::eof;
};

int main() {
    return lexy::match<Number>(lexy::zstring_input("123")) ? 0 : 1;
}
