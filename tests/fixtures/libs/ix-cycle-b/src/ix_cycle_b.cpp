#include "ix_cycle_b.hpp"
#ifdef IX_CYCLE_HAS_A
#include "ix_cycle_a.hpp"
#endif

int ix_cycle_b_value() {
#ifdef IX_CYCLE_HAS_A
    return 20 + ix_cycle_a_value();
#else
    return 20;
#endif
}
