#include <string>
#include <sqlite_orm/sqlite_orm.h>

int main() {
    struct User { int id; std::string name; };
    using namespace sqlite_orm;
    auto storage = make_storage("", make_table("users", make_column("id", &User::id, primary_key()), make_column("name", &User::name)));
    storage.sync_schema();
    storage.replace(User{1, "a"});
    return storage.count<User>() == 1 ? 0 : 1;
}
