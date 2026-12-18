#include "ix_cycle_a.hpp"
#ifdef IX_CYCLE_HAS_B
#include "ix_cycle_b.hpp"
#endif

int ix_cycle_a_value() {
#ifdef IX_CYCLE_HAS_B
    return 10 + ix_cycle_b_value();
#else
    return 10;
#endif
}
