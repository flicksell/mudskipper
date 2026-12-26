#include <pthread.h>

int main() {
    pthread_mutex_t m;
    if (pthread_mutex_init(&m, nullptr) != 0) return 1;
    pthread_mutex_lock(&m);
    pthread_mutex_unlock(&m);
    pthread_mutex_destroy(&m);
    pthread_t tid;
    auto fn = +[](void *p) -> void * { *static_cast<int *>(p) = 42; return nullptr; };
    int v = 0;
    if (pthread_create(&tid, nullptr, fn, &v) != 0) return 1;
    pthread_join(tid, nullptr);
    return v == 42 ? 0 : 1;
}
