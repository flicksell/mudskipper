#include <sw/redis++/redis++.h>

int main() {
    sw::redis::ConnectionOptions options = sw::redis::Uri("tcp://127.0.0.1:6379/1").connection_options();
    sw::redis::Redis redis(options);
    return options.port == 6379 && options.db == 1 ? 0 : 1;
}
