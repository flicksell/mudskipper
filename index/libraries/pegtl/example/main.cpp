#include <string_view>
#include <tao/pegtl.hpp>

int main() {
    using number = tao::pegtl::seq<tao::pegtl::plus<tao::pegtl::digit>, tao::pegtl::eof>;
    tao::pegtl::text_view_input in(std::string_view("123"));
    return tao::pegtl::parse<number>(in) ? 0 : 1;
}
