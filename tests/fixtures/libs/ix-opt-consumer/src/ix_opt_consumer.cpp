#include "ix_opt_consumer.hpp"
#ifdef IX_HAS_OPT_DEP
#include "ix_opt_dep.hpp"
#endif

int ix_opt_consumer_value() {
#ifdef IX_HAS_OPT_DEP
    return 1000 + ix_opt_dep_value();
#else
    return 1000;
#endif
}
