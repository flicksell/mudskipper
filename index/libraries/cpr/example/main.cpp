#include <cpr/cpr.h>

int main() {
    cpr::Url url{"http://localhost/"};
    return url.str() == "http://localhost/" ? 0 : 1;
}
