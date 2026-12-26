#include <cstdint>
#include <iostream>
#include <termcolor/termcolor.hpp>

int main() {
    std::cout << termcolor::green << "hello" << termcolor::reset << std::endl;
    return std::cout ? 0 : 1;
}
