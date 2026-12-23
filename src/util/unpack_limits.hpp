// How much an archive may unpack to. See docs/contracts/store.md, "Unpacking".
#pragma once
#include <cstdint>

#include "util/result.hpp"

namespace mud {

// Far above any real library's, so that only an archive made to fill a disk reaches one.
struct UnpackLimits {
  std::uint64_t bytes = std::uint64_t{20} << 30;     // 20 GB in all
  std::uint64_t entries = 2'000'000;
  std::uint64_t ratio = 250;                         // to the size of the archive,
  std::uint64_t ratio_from = std::uint64_t{64} << 20; // once more than this is unpacked
};

// UnpackLimits's own values, or none (every one 0) when MUD_UNPACK_LIMITS is `off`.
UnpackLimits unpack_limits();

// Counts what one archive of `archive_size` bytes unpacks to, and says when it is too much.
class UnpackMeter {
public:
  UnpackMeter(std::uint64_t archive_size, const UnpackLimits& limits)
      : archive_size_(archive_size), limits_(limits) {}

  Result<void> add_entry();
  // Before they are written.
  Result<void> add_bytes(std::uint64_t count);

private:
  std::uint64_t archive_size_;
  UnpackLimits limits_;
  std::uint64_t entries_ = 0;
  std::uint64_t bytes_ = 0;
};

} // namespace mud
