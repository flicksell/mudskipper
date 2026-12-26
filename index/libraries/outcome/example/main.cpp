#include <system_error>
#include <outcome.hpp>

int main() {
    namespace outcome = OUTCOME_V2_NAMESPACE;
    outcome::result<int> bad = std::make_error_code(std::errc::invalid_argument);
    return !bad && bad.error() == std::errc::invalid_argument ? 0 : 1;
}
