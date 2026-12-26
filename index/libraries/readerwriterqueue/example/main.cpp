#include <readerwriterqueue.h>

int main() {
    moodycamel::ReaderWriterQueue<int> queue(8);
    int item = 0;
    return queue.enqueue(7) && queue.try_dequeue(item) && item == 7 ? 0 : 1;
}
