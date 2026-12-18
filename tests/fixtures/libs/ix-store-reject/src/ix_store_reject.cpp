#include "ix_store_reject.hpp"
#ifdef IX_STORE_REJECT_FOUND_BASE
#include "ix_base.hpp"
#endif

int ix_store_reject_value() {
#ifdef IX_STORE_REJECT_FOUND_BASE
    return ix_base_value() + 1;
#else
    return 0;
#endif
}
