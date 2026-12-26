#include <glog/logging.h>

int main() {
    google::InitGoogleLogging("corpus");
    google::ShutdownGoogleLogging();
    return 0;
}
