#include "ix_base.hpp"

namespace {
int g_ix_base_token = 101;
}

int ix_base_value() {
    return g_ix_base_token;
}

int* ix_base_instance_addr() {
    return &g_ix_base_token;
}
