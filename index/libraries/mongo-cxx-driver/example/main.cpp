#include <bsoncxx/builder/basic/document.hpp>
#include <bsoncxx/builder/basic/kvp.hpp>
#include <mongocxx/instance.hpp>
#include <mongocxx/uri.hpp>

int main() {
    mongocxx::instance instance{};
    mongocxx::uri uri{"mongodb://localhost:27017/test"};
    auto doc = bsoncxx::builder::basic::make_document(bsoncxx::builder::basic::kvp("a", 1));
    return uri.database() == "test" && doc.view()["a"].get_int32().value == 1 ? 0 : 1;
}
