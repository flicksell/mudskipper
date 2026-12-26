#include <pqxx/pqxx>

int main() {
    return pqxx::to_string(42) == "42" && pqxx::from_string<int>("42") == 42 ? 0 : 1;
}
