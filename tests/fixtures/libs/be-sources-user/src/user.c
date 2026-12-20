/* Fixture library without a CMake build that needs another one, be-sources, which its
   `sources` recipe names in `deps`: built from its sources against be-sources' headers. */
#include "be_user/user.h"

int be_user_answer(void) { return be_sources_answer() + 100; }
