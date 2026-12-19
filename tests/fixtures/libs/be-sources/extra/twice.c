/* A second library of the same source, which uses the first, as inih's INIReader uses libinih. */
#include "be_sources/answer.h"
#include "be_sources/twice.h"
int be_sources_twice(void) { return 2 * be_sources_answer(); }
