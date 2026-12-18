#include "ix_leak_header.hpp"
#ifdef IX_USE_DECOY_HEADER
#include "ix_decoy_only.hpp"
#endif

int ix_leak_header_value() {
#ifdef IX_USE_DECOY_HEADER
    return ix_decoy_header_marker();
#else
    return 1202;
#endif
}
