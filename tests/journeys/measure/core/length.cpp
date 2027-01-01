#include <measure/length.hpp>

#include <factors.h>

#include <fmt/format.h>

namespace measure {
Length feet(double value) { return {value * METRES_IN_A_FOOT}; }
std::string text(Length length) { return fmt::format("{:.2f} m", length.metres); }
}
