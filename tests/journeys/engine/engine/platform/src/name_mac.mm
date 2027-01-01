#import <Foundation/Foundation.h>

#include "platform/platform.hpp"

std::string platform::name() {
  @autoreleasepool {
    return [[NSProcessInfo processInfo] operatingSystemVersionString].length > 0 ? "macOS, says Foundation" : "macOS";
  }
}
