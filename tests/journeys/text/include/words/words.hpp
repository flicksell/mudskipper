#pragma once

#include <map>
#include <string>
#include <string_view>

namespace words {

// How often each word is in a UTF-8 text, without regard to upper and lower case.
std::map<std::string, int> count(std::string_view text);

// The text in lower case, and composed, so that a letter with an accent is one letter.
std::string fold(std::string_view text);

std::string pack(const std::string& data);
std::string unpack(const std::string& packed);

}  // namespace words
