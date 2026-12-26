#include <yojimbo.h>

int main() {
    if (!InitializeYojimbo()) return 1;
    bool ok = yojimbo::Address(127, 0, 0, 1, 40000).IsValid();
    ShutdownYojimbo();
    return ok ? 0 : 1;
}
