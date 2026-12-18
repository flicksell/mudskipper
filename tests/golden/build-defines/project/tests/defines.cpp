#include <cstring>

#ifndef APP_FLAG
#error "APP_FLAG comes from [build] defines"
#endif

int main() { return APP_MODE == 2 && std::strcmp(APP_NAME, "flags app") == 0 ? 0 : 1; }
