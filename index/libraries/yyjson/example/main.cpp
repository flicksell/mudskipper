#include <yyjson.h>

int main() {
    yyjson_doc *doc = yyjson_read("{\"a\":42}", 8, 0);
    int ok = yyjson_get_int(yyjson_obj_get(yyjson_doc_get_root(doc), "a")) == 42;
    yyjson_doc_free(doc);
    return ok ? 0 : 1;
}
