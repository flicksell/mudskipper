// Files compiled into the binary. See docs/contracts/README.md, "Code rules".
//
// The bootstrap build embeds the files of `index/` that mud reads, every `*.cmake` file under
// `src/` and every `*.txt` file under `docs/help/`, each under its path relative to the
// repository root with '/' separators: "index/libraries/zlib/library.toml",
// "src/intercept/mud-hook.cmake", "docs/help/manifest.txt". The bytes are those of the file.
#pragma once
#include <optional>
#include <string_view>
#include <vector>

namespace mud {

// The contents of one embedded file, or nullopt when there is none of that name.
std::optional<std::string_view> embedded_file(std::string_view name);

// The names of the embedded files that start with `prefix`, sorted.
std::vector<std::string_view> embedded_files(std::string_view prefix);

} // namespace mud
