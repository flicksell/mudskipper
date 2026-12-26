#include <restinio/core.hpp>

int main() {
    auto params = restinio::parse_query("a=1&b=2");
    auto router = std::make_unique<restinio::router::express_router_t<>>();
    router->http_get("/", [](auto request, auto) { return request->create_response().set_body("hello").done(); });
    return params["b"] == "2" ? 0 : 1;
}
