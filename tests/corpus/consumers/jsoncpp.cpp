#include <json/json.h>

int main() {
    Json::Value root;
    root["ok"] = true;
    return root["ok"].asBool() ? 0 : 1;
}
