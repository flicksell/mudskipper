#include "ix_closure_top.hpp"
#include "ix_needs_closure.hpp"

int ix_closure_top_value() {
    return ix_needs_closure_value() + 10;
}
