#include <argon2.h>
#include <cstdint>

int main() {
    uint8_t hash[32]{};
    const char *pwd = "password";
    const char *salt = "somesalt";
    int rc = argon2id_hash_raw(1, 1 << 10, 1, pwd, 8, salt, 8, hash, sizeof(hash));
    return rc == ARGON2_OK ? 0 : 1;
}
