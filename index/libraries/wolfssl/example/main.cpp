#include <wolfssl/options.h>
#include <wolfssl/ssl.h>

int main() {
    if (wolfSSL_Init() != WOLFSSL_SUCCESS) return 1;
    WOLFSSL_CTX *context = wolfSSL_CTX_new(wolfTLS_client_method());
    if (context == nullptr) return 1;
    wolfSSL_CTX_free(context);
    wolfSSL_Cleanup();
    return 0;
}
