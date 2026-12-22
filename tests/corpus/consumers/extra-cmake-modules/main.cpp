#include <string_view>

#include "corpus_version.h"

int main() { return std::string_view(CORPUS_VERSION_STRING) == "1.2.3" ? 0 : 1; }
