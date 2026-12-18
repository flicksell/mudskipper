#include "ix_names_lookup.hpp"

int ix_names_lookup_value() {
#ifdef IX_NAMES_WAS_FOUND
    return 999;
#else
    return 600;
#endif
}
