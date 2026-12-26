#include <rapidjson/document.h>

int main() {
    rapidjson::Document d;
    d.Parse("{\"ok\":true}");
    return (!d.HasParseError() && d["ok"].GetBool()) ? 0 : 1;
}
