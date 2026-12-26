#include <jsoncons/json.hpp>
#include <jsoncons_ext/jsonpath/jsonpath.hpp>

int main() {
    auto doc = jsoncons::json::parse(R"({"a":[1,2,3]})");
    return jsoncons::jsonpath::json_query(doc, "$.a[1]")[0].as<int>() == 2 ? 0 : 1;
}
