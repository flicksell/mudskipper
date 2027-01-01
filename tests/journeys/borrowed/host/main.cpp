#include <cstdio>

#if defined(_WIN32)
#include <winsock2.h>

int main() {
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
  char name[256] = "";
  std::printf("%s\n", gethostname(name, sizeof name) == 0 ? "windows answers" : "nothing");
  WSACleanup();
}
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

int main() {
  CFTypeRef found = IOServiceMatching("IOPlatformExpertDevice");
  std::puts(found ? "macos answers" : "nothing");
  if (found) CFRelease(found);
}
#else
#include <crypt.h>

int main() { std::puts(crypt("secret", "$6$salt$") ? "linux answers" : "nothing"); }
#endif
