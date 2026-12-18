#include "ix_fc_vendor.hpp"
#include "ix_vendored_payload.hpp"

int ix_fc_vendor_value() {
    return ix_vendored_payload_value() + 1;
}
