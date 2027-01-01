#include <windows.h>

#include "platform/platform.hpp"

std::string platform::name() { return GetSystemMetrics(SM_CXSCREEN) >= 0 ? "Windows, says user32" : "Windows"; }
