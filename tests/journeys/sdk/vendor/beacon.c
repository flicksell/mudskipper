#include "beacon.h"

#include <string.h>

#ifdef BEACON_STATIC
#define FORM "static"
#else
#define FORM "shared"
#endif

#ifdef BEACON_DEBUG
#define BUILD "debug"
#else
#define BUILD "release"
#endif

const char* beacon_version(void) { return BEACON_HEADER_VERSION; }
const char* beacon_kind(void) { return FORM " " BUILD; }
int beacon_flashes(const char* text) { return (int)strlen(text) * 2; }
