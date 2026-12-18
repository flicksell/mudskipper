#include "ix_fc_consumer.hpp"
#include "ix_base.hpp"

int ix_fc_value() {
    return ix_base_value() + 400;
}

int* ix_fc_base_addr() {
    return ix_base_instance_addr();
}
