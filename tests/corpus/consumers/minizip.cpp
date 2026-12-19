#include <mz.h>
#include <mz_strm_mem.h>

int main() {
    void *mem = mz_stream_mem_create();
    if (!mem) return 1;
    mz_stream_mem_delete(&mem);
    return 0;
}
