#include <signpost/system.hpp>

#include <unistd.h>

namespace signpost {

std::string machine_name() {
  char name[256] = "";
  gethostname(name, sizeof name);
  return name;
}

}  // namespace signpost
