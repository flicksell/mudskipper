#include <jwt-cpp/jwt.h>

int main() {
    auto token = jwt::create().set_issuer("mud").sign(jwt::algorithm::hs256{"secret"});
    jwt::verify().allow_algorithm(jwt::algorithm::hs256{"secret"}).with_issuer("mud").verify(jwt::decode(token));
    return 0;
}
