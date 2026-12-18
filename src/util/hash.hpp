#pragma once
#include <filesystem>
#include <string>
#include <string_view>

#include "util/result.hpp"

namespace mud {

// Lower-case hexadecimal SHA-256.
std::string sha256_hex(std::string_view bytes);
Result<std::string> sha256_file(const std::filesystem::path& path);

} // namespace mud
