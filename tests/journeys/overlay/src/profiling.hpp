#pragma once

// The profiler is there while we work on the game, and not in the one we give away.
#if __has_include(<tracy/Tracy.hpp>)
#include <tracy/Tracy.hpp>
#else
#define ZoneScoped
#define FrameMark
#endif
