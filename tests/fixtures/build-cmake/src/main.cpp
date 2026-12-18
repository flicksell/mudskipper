#include <cstdio>

#define STR_IMPL(x) #x
#define STR(x) STR_IMPL(x)

#ifndef FROM_BUILD_CMAKE
#define FROM_BUILD_CMAKE 0
#endif
#ifndef HAS_PROJECT_DIR
#define HAS_PROJECT_DIR 0
#endif
#ifndef HAS_MUD_BINS
#define HAS_MUD_BINS 0
#endif
#ifndef HOOK_PKG
#define HOOK_PKG unset
#endif
#ifndef HOOK_VER
#define HOOK_VER unset
#endif
#ifndef HOOK_PROFILE
#define HOOK_PROFILE unset
#endif

int main() {
  std::printf("from_cmake=%d project_dir=%d bins=%d pkg=%s ver=%s profile=%s\n",
              FROM_BUILD_CMAKE, HAS_PROJECT_DIR, HAS_MUD_BINS,
              STR(HOOK_PKG), STR(HOOK_VER), STR(HOOK_PROFILE));
  return 0;
}
