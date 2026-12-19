#include <libpq-fe.h>

int main() {
    if (PQlibVersion() <= 0) return 1;
    char *err = nullptr;
    PQconninfoOption *opts = PQconninfoParse("host=localhost", &err);
    if (!opts) {
        if (err) PQfreemem(err);
        return 1;
    }
    PQconninfoFree(opts);
    return 0;
}
