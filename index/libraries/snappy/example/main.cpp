#include <string>
#include <snappy.h>

int main() {
    std::string out;
    snappy::Compress("hello", 5, &out);
    return !out.empty() ? 0 : 1;
}
