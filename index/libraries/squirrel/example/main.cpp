#include <squirrel.h>
#include <sqstdmath.h>

int main() {
    HSQUIRRELVM vm = sq_open(1024);
    sq_pushroottable(vm);
    bool ok = SQ_SUCCEEDED(sqstd_register_mathlib(vm));
    sq_close(vm);
    return ok ? 0 : 1;
}
