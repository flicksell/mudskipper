#include "ix_req_optdep.hpp"
#include "ix_opt_dep.hpp"

int ix_req_optdep_value() {
    return 2000 + ix_opt_dep_value();
}
