#include "image.h"
#include "widget.hpp"
#ifndef IMAGE_BUILD
#error IMAGE_BUILD is missing
#endif
int image() { return scale(IMAGE_MAX) + pipe_end() + widget_value(); }
