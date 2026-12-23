// Reading a compressed file as the bytes it was made from, in this process: gzip, bzip2, xz and
// zstd, told apart by their first bytes. See docs/contracts/store.md, "Sources".
#pragma once
#include <cstddef>
#include <filesystem>
#include <memory>

#include "util/result.hpp"

namespace mud {

class ByteStream {
public:
  virtual ~ByteStream() = default;
  // Up to `size` bytes into `into`, and how many; 0 only at the end. Errors say what is wrong
  // with the data, without the file's name.
  virtual Result<std::size_t> read(char* into, std::size_t size) = 0;
};

// The bytes of `file`, decompressed when it starts as one of the four does, else as they are.
Result<std::unique_ptr<ByteStream>> open_decompressed(const std::filesystem::path& file);

} // namespace mud
