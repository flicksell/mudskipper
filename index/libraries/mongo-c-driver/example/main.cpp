#include <mongoc/mongoc.h>

int main() {
    mongoc_init();
    mongoc_uri_t *uri = mongoc_uri_new("mongodb://localhost:27017/test");
    int ok = uri != nullptr && mongoc_uri_get_hosts(uri)->port == 27017;
    mongoc_uri_destroy(uri);
    mongoc_cleanup();
    return ok ? 0 : 1;
}
