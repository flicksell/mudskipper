#include <openssl/ssl.h>

int main() {
    return TLS_client_method() != nullptr ? 0 : 1;
}
