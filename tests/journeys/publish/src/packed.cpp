#include <trail/packed.hpp>

#include <zlib.h>

#include <trail/trail.hpp>

namespace trail {

std::size_t packed_size(const std::vector<Step>& steps) {
  const std::string text = describe(steps);
  uLongf size = compressBound(static_cast<uLong>(text.size()));
  std::vector<Bytef> packed(size);
  compress(packed.data(), &size, reinterpret_cast<const Bytef*>(text.data()), static_cast<uLong>(text.size()));
  return size;
}

}  // namespace trail
