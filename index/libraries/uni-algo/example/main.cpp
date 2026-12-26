#include <string>
#include <uni_algo/case.h>

int main() {
    return una::cases::to_uppercase_utf8("abc") == "ABC" ? 0 : 1;
}
