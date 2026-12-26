extern "C" {
#include <unibilium.h>
}

int main() {
    unibi_term *ut = unibi_dummy();
    if (!ut) return 1;
    unibi_destroy(ut);
    return 0;
}
