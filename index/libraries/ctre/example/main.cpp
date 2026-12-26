#include <string_view>
#include <ctre.hpp>

int main() {
    auto found = ctre::match<"([a-z]+)=([0-9]+)">(std::string_view("port=80"));
    return found && found.get<2>().to_number() == 80 ? 0 : 1;
}
