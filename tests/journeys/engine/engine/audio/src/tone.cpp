#include "audio/tone.hpp"

#include <cmath>

float audio::tone(float seconds) { return std::sin(seconds * 440.0f * 6.2831853f); }
