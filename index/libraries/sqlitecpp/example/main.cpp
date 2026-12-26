#include <SQLiteCpp/SQLiteCpp.h>

int main() {
    SQLite::Database db(":memory:", SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    db.exec("CREATE TABLE t (id INTEGER)");
    db.exec("INSERT INTO t VALUES (7)");
    return db.execAndGet("SELECT id FROM t").getInt() == 7 ? 0 : 1;
}
