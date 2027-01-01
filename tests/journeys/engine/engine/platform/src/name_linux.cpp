#include <sys/utsname.h>

#include "platform/platform.hpp"

std::string platform::name() {
  utsname system{};
  return uname(&system) == 0 ? std::string(system.sysname) + ", says uname" : "Linux";
}
