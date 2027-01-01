#include <sodium.h>

#include <cstdio>

int main() {
  if (sodium_init() < 0) return 1;
  unsigned char hash[crypto_generichash_BYTES];
  const unsigned char text[] = "hello";
  crypto_generichash(hash, sizeof hash, text, 5, nullptr, 0);
  std::printf("sealed: %02x%02x\n", hash[0], hash[1]);
}
