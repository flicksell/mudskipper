#include <tabulate/table.hpp>

int main() {
    tabulate::Table table;
    table.add_row({"name", "size"});
    return table.str().find("name") != std::string::npos ? 0 : 1;
}
