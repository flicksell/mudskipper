#include "ix_modonly_consumer.hpp"
#include <zlib.h>

int ix_modonly_consumer_value() {
    return ix_modonly_zlib_val() + 1;
}
