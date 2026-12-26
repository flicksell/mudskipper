#include <zmq.h>

int main() {
    int major = 0, minor = 0, patch = 0;
    zmq_version(&major, &minor, &patch);
    return major == 4 ? 0 : 1;
}
