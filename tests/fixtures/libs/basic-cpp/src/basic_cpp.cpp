#include "basic_cpp.hpp"

// MSVC leaves __cplusplus at 199711L unless given /Zc:__cplusplus, and gives the standard in
// _MSVC_LANG.
#ifdef _MSVC_LANG
#define BASIC_CPP_STANDARD _MSVC_LANG
#else
#define BASIC_CPP_STANDARD __cplusplus
#endif

int basic_cpp_std() {
#if BASIC_CPP_STANDARD >= 202302L
  return 23;
#elif BASIC_CPP_STANDARD >= 202002L
  return 20;
#elif BASIC_CPP_STANDARD >= 201703L
  return 17;
#elif BASIC_CPP_STANDARD >= 201402L
  return 14;
#else
  return 11;
#endif
}
