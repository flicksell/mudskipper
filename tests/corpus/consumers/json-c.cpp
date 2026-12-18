#include <json-c/json.h>

int main() {
    json_object *obj = json_object_new_int(42);
    if (!obj) return 1;
    int ok = (json_object_get_int(obj) == 42);
    json_object_put(obj);
    return ok ? 0 : 1;
}
