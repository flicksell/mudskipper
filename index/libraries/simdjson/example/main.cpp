#include <simdjson.h>

int main() {
    simdjson::ondemand::parser parser;
    simdjson::padded_string json("{\"ok\":true}", 11);
    simdjson::ondemand::document doc;
    if (parser.iterate(json).get(doc) != simdjson::SUCCESS) return 1;
    bool ok = false;
    if (doc["ok"].get_bool().get(ok) != simdjson::SUCCESS) return 1;
    return ok ? 0 : 1;
}
