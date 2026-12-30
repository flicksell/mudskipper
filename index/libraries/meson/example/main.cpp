#include <string_view>

#include "greeting.h"

int main() { return std::string_view(GREETING_VERSION) == "1.2.3" ? 0 : 1; }
