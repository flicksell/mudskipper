// Conversions, error text and other small things at the Windows API boundary. Windows only.
#pragma once
#ifdef _WIN32
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace mud::win32 {

// UTF-8 to and from the UTF-16 the wide Windows functions take. Invalid input is replaced, not
// rejected.
std::wstring wide(std::string_view utf8);
std::string utf8(std::wstring_view wide);

// `text` in UTF-8, where a line that is not is one of a program that wrote in the code page of a
// console: that which Windows gives a new one.
std::string text_of_tool(std::string_view text);

// Has the console on stderr read escape sequences, which it shows as text until a program asks it
// to. False when it cannot.
bool read_escape_sequences();

// The system's text for a GetLastError() code, on one line, without a trailing full stop.
std::string error_text(unsigned long code);

// Who runs mud, as the text of the user's SID.
std::string current_user();

// Whose `path` is, a link not followed: the text of the owner's SID, or nothing when `path` does
// not exist. What belongs to the Administrators, the system or the Windows installer belongs to
// whoever runs mud (`user`, a current_user()): they may change that user's files anyway, and what
// an administrator makes from an elevated prompt belongs to the group. An owner that cannot be
// read is nobody's.
std::optional<std::string> owner_of(const std::filesystem::path& path, const std::string& user);

// The text value `name` of the key `key` of the local machine, as 32-bit programs see it, where
// installers write; empty when there is none.
std::string machine_registry_text(std::string_view key, std::string_view name);

} // namespace mud::win32
#endif
