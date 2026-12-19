#include <check.h>

int main() {
    Suite *s = suite_create("smoke");
    if (!s) return 1;
    SRunner *sr = srunner_create(s);
    srunner_run_all(sr, CK_SILENT);
    int failed = srunner_ntests_failed(sr);
    srunner_free(sr);
    return failed == 0 ? 0 : 1;
}
