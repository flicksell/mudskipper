#include <TaskScheduler.h>

int main() {
    enki::TaskScheduler ts;
    ts.Initialize(2);
    unsigned int n = ts.GetNumTaskThreads();
    ts.WaitforAllAndShutdown();
    return n >= 2 ? 0 : 1;
}
