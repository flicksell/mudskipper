// manifest.md, "Credentials".
#include "util/credentials.hpp"

#include "doctest/doctest.h"

#include <string>

TEST_CASE("credentials: a user name and a password are left out of every URL") {
  const struct {
    std::string text;
    std::string clean;
  } rows[] = {
      {"https://user:pass@host/x.git", "https://host/x.git"},
      {"https://token@host:8443/x.git", "https://host:8443/x.git"},
      {"HTTP://user:p@ss@host/x@y", "HTTP://host/x@y"},
      {"git+https://user:pass@host/x?tag=v1#abc", "git+https://host/x?tag=v1#abc"},
      {"ssh://git:pass@host/x", "ssh://git@host/x"},
      {"git+ssh://git:pass@host:22/x", "git+ssh://git@host:22/x"},
      {"fatal: 'https://a:b@h/x' and https://c@h/y: no", "fatal: 'https://h/x' and https://h/y: no"},
      {"https://a:b@host", "https://host"},
  };
  for (const auto& row : rows) {
    CAPTURE(row.text);
    CHECK(mud::without_credentials(row.text) == row.clean);
    CHECK(mud::has_credentials(row.text));
    CHECK_FALSE(mud::has_credentials(row.clean));
  }
  for (const std::string plain :
       {"", "https://host/x@y.git", "ssh://git@host/x", "git@host:x.git", "file:///a@b/x",
        "../a@b", "C:/x", "mail a@b.c: see https://host", "://"}) {
    CAPTURE(plain);
    CHECK(mud::without_credentials(plain) == plain);
  }
}
