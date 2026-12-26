#include <CUnit/CUnit.h>

int main() {
    if (CU_initialize_registry() != CUE_SUCCESS) return 1;
    CU_cleanup_registry();
    return 0;
}
