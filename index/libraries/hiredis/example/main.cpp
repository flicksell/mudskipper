#include <hiredis/hiredis.h>

int main() {
    redisReader *r = redisReaderCreate();
    if (!r) return 1;
    redisReaderFree(r);
    return 0;
}
