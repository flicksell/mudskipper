#include <capnp/message.h>
#include <kj/common.h>

int main() {
    capnp::MallocMessageBuilder msg;
    return CAPNP_VERSION >= 1000000 && msg.getSegmentsForOutput().size() == 0 ? 0 : 1;
}
