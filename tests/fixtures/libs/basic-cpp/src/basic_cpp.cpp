#include "basic_cpp.hpp"

int basic_cpp_std() {
#if __cplusplus >= 202302L
  return 23;
#elif __cplusplus >= 202002L
  return 20;
#elif __cplusplus >= 201703L
  return 17;
#elif __cplusplus >= 201402L
  return 14;
#else
  return 11;
#endif
}
