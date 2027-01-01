#include <unistd.h>
#include "image.h"
int pipe_end() { return getpid() > 0 ? 0 : 1; }
