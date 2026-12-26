#include <absl/strings/str_cat.h>

int main() {
    return absl::StrCat("a", "b") == "ab" ? 0 : 1;
}
