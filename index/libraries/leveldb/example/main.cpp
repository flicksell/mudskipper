#include <leveldb/db.h>
#include <leveldb/write_batch.h>

int main() {
    leveldb::WriteBatch batch;
    batch.Put("key", "value");
    return batch.ApproximateSize() > 0 && leveldb::Status::OK().ok() ? 0 : 1;
}
