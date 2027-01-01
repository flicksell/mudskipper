#include <signpost/system.hpp>

#include <winsock2.h>
#include <windows.h>

#include <vector>

namespace signpost {

// What Explorer shows among the details of this program.
static std::string product() {
  wchar_t file[MAX_PATH];
  GetModuleFileNameW(nullptr, file, MAX_PATH);
  std::vector<char> about(GetFileVersionInfoSizeW(file, nullptr));
  if (about.empty() || !GetFileVersionInfoW(file, 0, static_cast<DWORD>(about.size()), about.data())) {
    return "no product";
  }
  void* found = nullptr;
  UINT size = 0;
  if (!VerQueryValueW(about.data(), L"\\StringFileInfo\\040904b0\\ProductName", &found, &size) || size == 0) {
    return "a product without a name";
  }
  std::string name;
  for (const wchar_t* c = static_cast<const wchar_t*>(found); *c; ++c) name += static_cast<char>(*c);
  return name;
}

std::string machine_name() {
  WSADATA data;
  WSAStartup(MAKEWORD(2, 2), &data);
  char name[256] = "";
  gethostname(name, sizeof name);
  WSACleanup();
  return name;
}

std::string system_says() {
  // The first of the group icons, which is the one that Explorer shows.
  const bool icon = FindResourceW(nullptr, L"#1", L"#14") != nullptr;
  return std::string(icon ? "windows, with an icon" : "windows, without an icon") + ", " + product();
}

extern "C" int signpost_steps() { return 3; }

}  // namespace signpost
