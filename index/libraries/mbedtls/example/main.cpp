#include <mbedtls/ssl.h>

int main() {
    mbedtls_ssl_config conf;
    mbedtls_ssl_config_init(&conf);
    mbedtls_ssl_config_free(&conf);
    return 0;
}
