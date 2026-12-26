#include <cryptopp/sha.h>

int main() {
    CryptoPP::SHA256 hash;
    return hash.DigestSize() == 32 ? 0 : 1;
}
