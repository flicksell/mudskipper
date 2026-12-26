#include <maxminddb.h>

int main() {
    MMDB_s db;
    return MMDB_open("no-such-file.mmdb", MMDB_MODE_MMAP, &db) == MMDB_FILE_OPEN_ERROR ? 0 : 1;
}
