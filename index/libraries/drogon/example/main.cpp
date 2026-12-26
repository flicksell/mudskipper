#include <drogon/drogon.h>

int main() {
    return std::string(drogon::getVersion()).empty() ? 1 : 0;
}
