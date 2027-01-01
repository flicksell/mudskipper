#include <openssl/evp.h>
#include <openssl/opensslv.h>

#include <cstdio>

int main() {
  unsigned char hash[EVP_MAX_MD_SIZE];
  unsigned int size = 0;
  EVP_Digest("hello", 5, hash, &size, EVP_sha256(), nullptr);
  for (unsigned int i = 0; i < 4; ++i) std::printf("%02x", hash[i]);
  std::printf(" with %s\n", OPENSSL_VERSION_TEXT);
}
