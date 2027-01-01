#include <signpost/system.hpp>

#include <winsock2.h>
#include <windows.h>

namespace signpost {

std::string machine_name() {
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
  char name[256] = "";
  gethostname(name, sizeof name);
  WSACleanup();
  return name;
}

std::string system_says() {
  const bool icon = FindResourceW(nullptr, MAKEINTRESOURCEW(1), RT_GROUP_ICON) != nullptr;
  return icon ? "windows, with an icon" : "windows, without an icon";
}

extern "C" int signpost_steps() { return 3; }

}  // namespace signpost
