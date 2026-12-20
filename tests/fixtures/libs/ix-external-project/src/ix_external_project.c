#include "ix_external_project.h"
#include "inner_info.h"

const char *ix_ep_toolchain(void) { return INNER_TOOLCHAIN; }
const char *ix_ep_generator(void) { return INNER_GENERATOR; }
const char *ix_ep_c_compiler(void) { return INNER_C_COMPILER; }
