#include <crow.h>

// Asks the server itself, without a port.
int main() {
    crow::SimpleApp app;
    app.loglevel(crow::LogLevel::Warning);
    CROW_ROUTE(app, "/add/<int>/<int>")([](int a, int b) { return std::to_string(a + b); });
    app.validate();
    crow::request request;
    request.url = "/add/40/2";
    crow::response response;
    app.handle_full(request, response);
    return response.code == 200 && response.body == "42" ? 0 : 1;
}
