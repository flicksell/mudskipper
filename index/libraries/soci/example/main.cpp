#include <soci/soci.h>
#include <soci/sqlite3/soci-sqlite3.h>

int main() {
    soci::session sql(soci::sqlite3, ":memory:");
    int answer = 0;
    sql << "select 42", soci::into(answer);
    return answer == 42 ? 0 : 1;
}
