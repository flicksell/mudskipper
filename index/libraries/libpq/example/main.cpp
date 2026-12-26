#include <libpq-fe.h>
#include <openssl/crypto.h>
#include <openssl/ssl.h>
#include <string>

int main() {
    if (PQlibVersion() <= 0 || !OpenSSL_version(OPENSSL_VERSION)) return 1;
    SSL_CTX *context = SSL_CTX_new(TLS_client_method());
    if (!context) return 1;
    SSL_CTX_free(context);
    // Null in a libpq that was built without TLS.
    const char *tls = PQsslAttribute(nullptr, "library");
    if (!tls || std::string(tls) != "OpenSSL") return 1;
    char *err = nullptr;
    PQconninfoOption *opts = PQconninfoParse("host=localhost sslmode=verify-full", &err);
    if (!opts) {
        if (err) PQfreemem(err);
        return 1;
    }
    PQconninfoFree(opts);
    return 0;
}
