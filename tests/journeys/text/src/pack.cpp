#include <words/words.hpp>

#include <stdexcept>

#include <zstd.h>

namespace words {

static std::size_t checked(std::size_t result) {
  if (ZSTD_isError(result)) throw std::runtime_error(ZSTD_getErrorName(result));
  return result;
}

std::string pack(const std::string& data) {
  std::string packed(ZSTD_compressBound(data.size()), '\0');
  packed.resize(checked(ZSTD_compress(packed.data(), packed.size(), data.data(), data.size(), 9)));
  return packed;
}

std::string unpack(const std::string& packed) {
  const unsigned long long size = ZSTD_getFrameContentSize(packed.data(), packed.size());
  if (size == ZSTD_CONTENTSIZE_ERROR || size == ZSTD_CONTENTSIZE_UNKNOWN) throw std::runtime_error("nothing packed");
  std::string data(static_cast<std::size_t>(size), '\0');
  checked(ZSTD_decompress(data.data(), data.size(), packed.data(), packed.size()));
  return data;
}

}  // namespace words
