#include <moodycamel/concurrentqueue.h>

int main() {
    moodycamel::ConcurrentQueue<int> queue;
    int item = 0;
    return queue.enqueue(7) && queue.try_dequeue(item) && item == 7 ? 0 : 1;
}
