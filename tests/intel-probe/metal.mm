// The calls of Metal that MoltenVK makes for each device, one kind for each run.
#import <Metal/Metal.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>
static void encoder(id<MTLDevice> d, MTLDataType type, const char* name) {
  MTLArgumentDescriptor* a = [MTLArgumentDescriptor argumentDescriptor];
  a.index = 0; a.dataType = type; a.arrayLength = 0;
  a.access = type == MTLDataTypeSampler ? MTLArgumentAccessReadOnly : MTLArgumentAccessReadWrite;
  if (type == MTLDataTypeTexture) a.textureType = MTLTextureType2D;
  id<MTLArgumentEncoder> e = [d newArgumentEncoderWithArguments:@[ a ]];
  printf("  %s: %s length %lu alignment %lu\n", name, e ? "made" : "nil", (unsigned long)e.encodedLength, (unsigned long)e.alignment);
}
int main(int, char** argv) {
  setvbuf(stdout, nullptr, _IONBF, 0);
  @autoreleasepool {
    const char* what = argv[1];
    NSArray<id<MTLDevice>>* all = MTLCopyAllDevices();
    id<MTLDevice> standard = MTLCreateSystemDefaultDevice();
    printf("%s: %lu devices, default %s\n", what, (unsigned long)all.count, standard ? standard.name.UTF8String : "none");
    if (!all.count && standard) all = @[ standard ];
    for (id<MTLDevice> d in all) {
      printf(" %s (%s)\n", d.name.UTF8String, NSStringFromClass([(id)d class]).UTF8String);
      if (!strcmp(what, "list")) {
        printf("  low power %d headless %d unified %d registry %llx tier %ld buffer %lu\n", d.lowPower, d.headless, d.hasUnifiedMemory, d.registryID, (long)d.argumentBuffersSupport, (unsigned long)d.maxBufferLength);
        for (long f : {1001L, 1002L, 1003L, 1004L, 1005L, 1006L, 1007L, 1008L, 1009L, 2001L, 2002L, 3001L, 3002L, 3003L, 5001L, 5002L})
          if ([d supportsFamily:(MTLGPUFamily)f]) printf("  family %ld\n", f);
      }
      if (!strcmp(what, "texture")) encoder(d, MTLDataTypeTexture, what);
      if (!strcmp(what, "sampler")) encoder(d, MTLDataTypeSampler, what);
      if (!strcmp(what, "pointer")) encoder(d, MTLDataTypePointer, what);
      if (!strcmp(what, "counters")) {
        for (id<MTLCounterSet> s in d.counterSets) printf("  %s\n", s.name.UTF8String);
        for (long p = 0; p < 5; ++p) printf("  sampling %ld: %d\n", p, [d supportsCounterSampling:(MTLCounterSamplingPoint)p]);
      }
      if (!strcmp(what, "alignment"))
        for (long f = 1; f < 640; ++f) {
          if (!((f >= 10 && f <= 125 && f % 10 < 6) && (f == 10 || f == 20 || f == 25 || f == 30 || f == 55 || f == 70 || f == 80 || f == 90 || f == 105 || f == 115 || f == 125))) continue;
          printf("  format %ld:", f); printf(" %lu\n", (unsigned long)[d minimumTextureBufferAlignmentForPixelFormat:(MTLPixelFormat)f]);
        }
      if (!strcmp(what, "queue")) printf("  queue %p buffer %p\n", [d newCommandQueue], [d newBufferWithLength:256 options:0]);
      if (!strcmp(what, "setters") && [d respondsToSelector:@selector(setShouldMaximizeConcurrentCompilation:)]) { d.shouldMaximizeConcurrentCompilation = YES; printf("  set\n"); }
    }
    printf("%s: done\n", what);
  }
}
