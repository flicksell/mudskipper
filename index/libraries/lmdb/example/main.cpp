#include <lmdb.h>

int main() {
    MDB_env *env = nullptr;
    if (mdb_env_create(&env) != 0) return 1;
    int ok = mdb_env_set_maxdbs(env, 4);
    mdb_env_close(env);
    return ok;
}
