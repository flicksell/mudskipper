#include "ix_pc_consumer.hpp"
#include "ix_pc_provider.hpp"

int ix_pc_consumer_value() {
    return ix_pc_provider_value();
}

int ix_pc_consumer_used_pkgconfig() {
    return IX_PC_USED_PKGCONFIG;
}
