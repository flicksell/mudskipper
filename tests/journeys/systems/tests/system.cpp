#include <signpost/system.hpp>

int main() { return !signpost::machine_name().empty() && signpost::signpost_steps() == 3 ? 0 : 1; }
