#include <signpost/system.hpp>

#include <cstdio>

#if __has_include(<fmt/core.h>)
#include <fmt/core.h>
#endif

#ifndef SIGNPOST_BUILT_FOR
#define SIGNPOST_BUILT_FOR "nobody"
#endif

int main() {
  std::printf("built for %s\n", SIGNPOST_BUILT_FOR);
  std::printf("on %s\n", signpost::system_says().c_str());
  std::printf("%s, %d steps\n", signpost::machine_name().empty() ? "no name" : "it has a name", signpost::signpost_steps());
#if __has_include(<fmt/core.h>)
  fmt::print("with fmt\n");
#else
  std::puts("without fmt");
#endif
#ifdef __GXX_RTTI
  std::puts("with type information");
#endif
}
