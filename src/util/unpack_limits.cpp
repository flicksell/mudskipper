#include "util/unpack_limits.hpp"

#include <algorithm>
#include <limits>
#include <string>

#include "util/fs.hpp"
#include "util/names.hpp"

namespace mud {
namespace {

Result<void> too_much(const std::string& what) {
  const std::string variable(names::env_unpack_limits);
  return fail(what + ", more than a source has reason to",
              "if you trust it, set " + variable + "=off for this build");
}

} // namespace

UnpackLimits unpack_limits() {
  if (get_env(names::env_unpack_limits).value_or("") == "off") {
    return UnpackLimits{0, 0, 0, 0};
  }
  return {};
}

Result<void> UnpackMeter::add_entry() {
  ++entries_;
  if (limits_.entries != 0 && entries_ > limits_.entries) {
    return too_much("it holds over " + std::to_string(limits_.entries) + " entries");
  }
  return {};
}

Result<void> UnpackMeter::add_bytes(std::uint64_t count) {
  constexpr std::uint64_t most = std::numeric_limits<std::uint64_t>::max();
  bytes_ = count > most - bytes_ ? most : bytes_ + count;
  if (limits_.bytes != 0 && bytes_ > limits_.bytes) {
    return too_much("it unpacks to over " + std::to_string(limits_.bytes >> 20) + " MB");
  }
  if (limits_.ratio != 0 && bytes_ > limits_.ratio_from &&
      bytes_ / limits_.ratio > std::max<std::uint64_t>(archive_size_, 1)) {
    return too_much("it unpacks to over " + std::to_string(limits_.ratio) + " times its size of " +
                    std::to_string(archive_size_) + " bytes");
  }
  return {};
}

} // namespace mud
