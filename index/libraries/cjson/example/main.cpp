#include <cjson/cJSON.h>

int main() {
    cJSON *root = cJSON_Parse("{\"ok\":true}");
    if (!root) return 1;
    cJSON *ok = cJSON_GetObjectItemCaseSensitive(root, "ok");
    int rc = cJSON_IsTrue(ok) ? 0 : 1;
    cJSON_Delete(root);
    return rc;
}
