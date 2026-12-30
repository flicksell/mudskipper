#ifdef HAVE_STILT
#include <stilt.h>
#else
static int stilt_origin(void) { return 0; }
#endif
int wader_origin(void) { return stilt_origin() + 6; }
