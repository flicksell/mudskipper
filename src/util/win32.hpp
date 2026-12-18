// Conversions and error text at the Windows API boundary. Windows only; used inside util.
#pragma once
#ifdef _WIN32
#include <string>
#include <string_view>

namespace mud::win32 {

// UTF-8 to and from the UTF-16 the wide Windows functions take. Invalid input is replaced, not
// rejected.
std::wstring wide(std::string_view utf8);
std::string utf8(std::wstring_view wide);

// The system's text for a GetLastError() code, on one line, without a trailing full stop.
std::string error_text(unsigned long code);

} // namespace mud::win32
#endif
