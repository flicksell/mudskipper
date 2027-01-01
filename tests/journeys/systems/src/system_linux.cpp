#include <signpost/system.hpp>

#include <sys/utsname.h>

namespace signpost {

std::string system_says() {
  utsname about{};
  uname(&about);
  return std::string(about.sysname) == "Linux" ? "linux, says uname" : "something else";
}

}  // namespace signpost
