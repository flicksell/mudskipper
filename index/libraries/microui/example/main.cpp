extern "C" {
#include <microui.h>
}

int main() {
    static mu_Context context;
    mu_init(&context);
    return context.style != nullptr ? 0 : 1;
}
