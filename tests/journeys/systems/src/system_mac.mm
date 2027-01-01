#include <signpost/system.hpp>

#import <Foundation/Foundation.h>

namespace signpost {

std::string system_says() {
  @autoreleasepool {
    NSString* version = [[NSProcessInfo processInfo] operatingSystemVersionString];
    return version.length > 0 ? "macos, says Foundation" : "something else";
  }
}

}  // namespace signpost
