// User names and passwords in URLs: never kept, written or printed (manifest.md, "Credentials").
#pragma once
#include <string>
#include <string_view>

namespace mud {

// `text`, a URL or a message that holds some, with the user name and password of every
// `<scheme>://<user>:<password>@<host>` left out. The user name of an ssh URL stays
// (`ssh://git@host/x`): it says which account the key is for and is no secret. Git's
// `git@host:x` form has no place for a password and is left as it is.
std::string without_credentials(std::string_view text);

// Whether `url` holds what without_credentials leaves out.
bool has_credentials(std::string_view url);

// The help for a URL refused because of them.
inline constexpr const char* credentials_help =
    "leave them out of the URL: git asks its credential helpers, and `git config "
    "url.<base>.insteadOf` can add them on this machine; for an archive, put them into ~/.netrc";

} // namespace mud
