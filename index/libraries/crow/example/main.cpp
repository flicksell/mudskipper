#include <crow.h>

int main() {
    crow::SimpleApp app;
    CROW_ROUTE(app, "/")([] { return "ok"; });
    return 0;
}
