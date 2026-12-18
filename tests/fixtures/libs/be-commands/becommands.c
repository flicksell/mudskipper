#include "becommands.h"
#ifndef BE_COMMANDS_FLAG
#define BE_COMMANDS_FLAG 0
#endif
int be_commands_value(void) { return 30 + BE_COMMANDS_FLAG; }
