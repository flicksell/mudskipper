#ifdef _WIN32
#include "util/win32.hpp"

#include <algorithm>
#include <vector>

#include <windows.h>

#include <aclapi.h>
#include <sddl.h>

namespace mud::win32 {
namespace {

std::string sid_text(PSID sid) {
  wchar_t* text = nullptr;
  if (sid == nullptr || !ConvertSidToStringSidW(sid, &text)) {
    return {};
  }
  std::string result = utf8(text);
  LocalFree(text);
  return result;
}

} // namespace

std::wstring wide(std::string_view utf8) {
  if (utf8.empty()) {
    return {};
  }
  const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()),
                                       nullptr, 0);
  std::wstring result(static_cast<std::size_t>(size), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), result.data(),
                      size);
  return result;
}

std::string utf8(std::wstring_view wide) {
  if (wide.empty()) {
    return {};
  }
  const int size = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                       nullptr, 0, nullptr, nullptr);
  std::string result(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), result.data(), size,
                      nullptr, nullptr);
  return result;
}

std::string text_of_tool(std::string_view text) {
  std::string result;
  while (!text.empty()) {
    const std::string_view line = text.substr(0, std::min(text.find('\n'), text.size() - 1) + 1);
    text.remove_prefix(line.size());
    const int length = static_cast<int>(line.size());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, line.data(), length, nullptr, 0) != 0) {
      result += line;
      continue;
    }
    // Asked of the system: GetOEMCP() answers for this process, whose code pages are UTF-8.
    DWORD code_page = 0;
    if (GetLocaleInfoW(LOCALE_SYSTEM_DEFAULT, LOCALE_IDEFAULTCODEPAGE | LOCALE_RETURN_NUMBER,
                       reinterpret_cast<wchar_t*>(&code_page),
                       sizeof code_page / sizeof(wchar_t)) == 0) {
      code_page = 437;
    }
    const int size = MultiByteToWideChar(code_page, 0, line.data(), length, nullptr, 0);
    std::wstring read(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(code_page, 0, line.data(), length, read.data(), size);
    result += utf8(read);
  }
  return result;
}

bool read_escape_sequences() {
  const HANDLE console = GetStdHandle(STD_ERROR_HANDLE);
  DWORD mode = 0;
  return GetConsoleMode(console, &mode) != 0 &&
         ((mode & ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0 ||
          SetConsoleMode(console, mode | ENABLE_PROCESSED_OUTPUT |
                                      ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0);
}

std::string error_text(unsigned long code) {
  wchar_t* buffer = nullptr;
  const DWORD length = FormatMessageW(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, code, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
  std::string text = length == 0 ? std::string() : utf8(std::wstring_view(buffer, length));
  LocalFree(buffer);
  while (!text.empty() &&
         (text.back() == '\n' || text.back() == '\r' || text.back() == ' ' || text.back() == '.')) {
    text.pop_back();
  }
  if (text.empty()) {
    return "error " + std::to_string(code);
  }
  // Lower-case start, like the rest of mud's messages: "The system cannot find..." reads as
  // "the system cannot find..." after "cannot run x: ".
  if (text.size() > 1 && text[0] >= 'A' && text[0] <= 'Z' && !(text[1] >= 'A' && text[1] <= 'Z')) {
    text[0] = static_cast<char>(text[0] - 'A' + 'a');
  }
  return text;
}

std::string current_user() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return {};
  }
  DWORD size = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &size);
  std::vector<unsigned char> buffer(size);
  const bool read = size != 0 && GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
  CloseHandle(token);
  return read ? sid_text(reinterpret_cast<const TOKEN_USER*>(buffer.data())->User.Sid)
              : std::string();
}

std::optional<std::string> owner_of(const std::filesystem::path& path, const std::string& user) {
  const HANDLE file = CreateFileW(path.c_str(), READ_CONTROL,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                  OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  const std::string hidden = "hidden: " + path.string(); // equal to no other
  if (file == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND
               ? std::nullopt
               : std::optional<std::string>(hidden);
  }
  PSID sid = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  const DWORD error = GetSecurityInfo(file, SE_FILE_OBJECT, OWNER_SECURITY_INFORMATION, &sid,
                                      nullptr, nullptr, nullptr, &descriptor);
  CloseHandle(file);
  if (error != ERROR_SUCCESS) {
    return hidden;
  }
  const std::string owner = sid_text(sid); // empty on a file system that keeps no owners
  LocalFree(descriptor);
  for (const char* trusted :
       {"S-1-5-32-544", // the Administrators group
        "S-1-5-18",     // the system
        // The Windows installer, which owns the folder of the system's drive.
        "S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464"}) {
    if (owner == trusted) {
      return user;
    }
  }
  return owner;
}

std::string machine_registry_text(std::string_view key, std::string_view name) {
  const std::wstring path = wide(key);
  const std::wstring value = wide(name);
  constexpr DWORD kind = RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY;
  DWORD size = 0;
  if (RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), value.c_str(), kind, nullptr, nullptr,
                   &size) != ERROR_SUCCESS) {
    return {};
  }
  std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
  size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
  if (RegGetValueW(HKEY_LOCAL_MACHINE, path.c_str(), value.c_str(), kind, nullptr, buffer.data(),
                   &size) != ERROR_SUCCESS) {
    return {};
  }
  return utf8(buffer.data());
}

} // namespace mud::win32
#endif
