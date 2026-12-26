#include <gcrypt.h>

int main() {
    if (!gcry_check_version(GCRYPT_VERSION)) return 1;
    unsigned char digest[32];
    gcry_md_hash_buffer(GCRY_MD_SHA256, digest, "abc", 3);
    return digest[0] == 0xba ? 0 : 1;
}
