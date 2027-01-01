// What other programs print when something is wrong, by which mud knows what it was: each sign once,
// in the table of what it means. A wording that mud does not know yet is a line here and a test.
#pragma once
#include <algorithm>
#include <span>
#include <string>
#include <string_view>

namespace mud::signs {

using Sign = std::string_view;

// Whether `text` has one of `signs`.
inline bool says(std::string_view text, std::span<const Sign> signs) {
  return std::ranges::any_of(
      signs, [&](Sign sign) { return text.find(sign) != std::string_view::npos; });
}

// A message with a name in it: what is before the name and what is after it.
struct Named {
  Sign before, after;
};
// The name in the first such message of `text`, which is on one line; empty when there is none.
inline std::string_view name_in(std::string_view text, const Named& message) {
  const std::size_t at = text.find(message.before);
  if (at == std::string_view::npos) return {};
  text.remove_prefix(at + message.before.size());
  text = text.substr(0, text.find_first_of("\r\n"));
  const std::size_t end = text.find(message.after);
  return end == std::string_view::npos ? std::string_view() : text.substr(0, end);
}

// --- The system: the C library and Windows ----------------------------------------------------------

inline constexpr Sign disk_full[] = {
    "No space left on device",
    "not enough space on the disk", // ERROR_DISK_FULL
    "insufficient disk space",      // link.exe's LNK1180
};
// EACCES, EROFS and ERROR_ACCESS_DENIED. Without the first letter, which is a small one in mud's own
// messages on Windows (util/win32.cpp).
inline constexpr Sign no_permission[] = {"ermission denied", "ead-only file system",
                                         "ccess is denied"};
// A program for another system or processor was started.
inline constexpr Sign foreign_program[] = {
    "Exec format error",
    "cannot execute binary file",
    "Bad CPU type in executable", // macOS
    "is not compatible with the version of Windows",
};

// --- curl and git -----------------------------------------------------------------------------------

inline constexpr Sign no_connection[] = {
    "Could not resolve host", "Couldn't resolve host",  "Failed to connect",  "Couldn't connect",
    "Could not connect",      "Connection timed out",   "Operation timed out", "Connection refused",
    "Network is unreachable", "Could not resolve proxy"};
// There is no file of certificates to check a server with.
inline constexpr Sign no_certificates[] = {"error setting certificate", "Problem with the SSL CA cert",
                                           "CAfile: none", "curl: (77)"};
inline constexpr Sign untrusted_certificate[] = {
    "SSL certificate problem",      "certificate verification failed",
    "certificate verify failed",    "certificate signer not trusted",
    "unable to get local issuer certificate", "SEC_E_UNTRUSTED_ROOT", "curl: (60)"};
// The certificate names no list of revoked ones, as that of a company's proxy, or the list cannot be
// had: Windows' curl stops at both.
inline constexpr Sign no_revocation_list[] = {"0x80092012", "0x80092013"};
// curl's numbers, since its words change between versions: a part of the file only, too slow or
// silent, no answer, and a connection that failed while it was read. Then git's words.
inline constexpr Sign connection_broke_off[] = {
    "curl: (18)", "curl: (28)", "curl: (52)", "curl: (56)", "early EOF", "unexpected disconnect",
    "Operation too slow", "Connection reset", "Connection was reset", "curl: (16)", "curl 18 ",
    "curl 56 ", "curl 92 "};
// The server is there, and has no such repository or does not let this user have it.
inline constexpr Sign no_repository[] = {"does not appear to be a git repository",
                                         "Repository not found", "Authentication failed"};

// --- Compilers and linkers -------------------------------------------------------------------------

inline constexpr Named missing_header[] = {
    {"Cannot open include file: '", "'"},                  // MSVC
    {"fatal error: '", "' file not found"},                // Clang
    {"error: '", "' file not found with <angled>"},        // Clang, of one that "..." would find
    {"fatal error: ", ": No such file or directory"},      // GCC
};
// The header that `line` says is missing, as the source writes it; empty when it says no such thing.
std::string_view header_missing_in(std::string_view line);

// The name follows, up to a colon, a blank or the end: GNU ld, lld, Apple's ld.
inline constexpr Sign missing_library[] = {"cannot find -l", "unable to find library -l",
                                           "library not found for -l"};
inline constexpr Named missing_library_quoted = {"library '", "' not found"}; // Apple's newer one
// A library that is not there, and a file that the linker makes and another program holds.
inline constexpr Named cannot_open = {"LNK1104: cannot open file '", "'"};
// What link.exe says of a library on its command line that is not there.
inline constexpr Named missing_input = {"LNK1181: cannot open input file '", "'"};
// The linker cannot write what it makes.
inline constexpr Named output_in_use[] = {{"LNK1168: cannot open ", " for writing"},
                                          cannot_open,
                                          {"cannot open output file ", ": Permission denied"}};
inline constexpr Named object_in_use = {"Cannot open compiler generated file: '",
                                        "': Permission denied"};

// A name in a source that no header has declared: Visual C++'s two, and Clang's.
inline constexpr Sign undeclared_name[] = {"error C2065", "error C3861", "undeclared identifier"};

inline constexpr Sign undefined_symbol[] = {"Undefined symbols",   // Apple
                                            "undefined reference", // GNU
                                            "undefined symbol",    // LLVM
                                            "unresolved external symbol"};
inline constexpr Sign undefined_main[] = {"undefined reference to `main'", "undefined symbol: main\n",
                                          "unresolved external symbol main ",
                                          "\"_main\", referenced from:"};

inline constexpr Sign damaged_library[] = {
    "is corrupt",         "corrupt file",      "file format not recognized", "file truncated",
    "not a mach-o file",  "unknown file type", "malformed archive",          "truncated or malformed"};

// --- CMake, Ninja and configure scripts ------------------------------------------------------------

inline constexpr Sign cmake_error = "CMake Error";
inline constexpr Sign step_failed = "FAILED: "; // Ninja, before the outputs of the step
inline constexpr Sign configure_failed = "rebuilding 'build.ninja': subcommand failed"; // Ninja
// "Maybe need administrative privileges.", which CMake breaks after this word.
inline constexpr Sign install_refused = "administrative";
inline constexpr Sign target_not_found = "but the target was not found";
// Of FindPkgConfig; a list follows.
inline constexpr Sign modules_not_found = "required packages were not found:";

// The target that `message`, an error of CMake's on one line, says there is none of, or empty.
std::string absent_target(std::string_view message);
// Whether CMake's `output` has such an error.
bool says_absent_target(std::string_view output);

// Autoconf's and Meson's: a program built for another system would have to run.
inline constexpr Sign cannot_run_built[] = {
    "cannot run test program while cross compiling", "cannot run C compiled programs",
    "cannot run C++ compiled programs", "an not run test applications in this cross environment"};

} // namespace mud::signs
