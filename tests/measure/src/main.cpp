#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <ktx.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>
std::uint64_t containers(int rounds);
namespace {
using Clock = std::chrono::steady_clock;
double since(Clock::time_point start) { return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); }
struct Layers final : JPH::BroadPhaseLayerInterface {
  JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
  JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer l) const override { return JPH::BroadPhaseLayer(JPH::BroadPhaseLayer::Type(l)); }
};
struct Pairs final : JPH::ObjectLayerPairFilter { bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override { return a || b; } };
struct Filter final : JPH::ObjectVsBroadPhaseLayerFilter { bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override { return a || b == JPH::BroadPhaseLayer(1); } };

void physics() {
  JPH::RegisterDefaultAllocator();
  JPH::Factory::sInstance = new JPH::Factory;
  JPH::RegisterTypes();
  {
    Layers layers; Pairs pairs; Filter filter;
    JPH::TempAllocatorImpl memory(32 * 1024 * 1024);
    JPH::JobSystemSingleThreaded jobs(JPH::cMaxPhysicsJobs);
    JPH::PhysicsSystem system;
    system.Init(2048, 0, 16384, 8192, layers, filter, pairs);
    auto& bodies = system.GetBodyInterface();
    bodies.CreateAndAddBody({new JPH::BoxShape({50, 1, 50}), JPH::RVec3(0, -1, 0), JPH::Quat::sIdentity(), JPH::EMotionType::Static, 0}, JPH::EActivation::DontActivate);
    const JPH::RefConst<JPH::Shape> box = new JPH::BoxShape({0.5f, 0.5f, 0.5f});
    JPH::BodyID last;
    for (int x = 0; x < 8; ++x) for (int y = 0; y < 8; ++y) for (int z = 0; z < 8; ++z)
      last = bodies.CreateAndAddBody({box, JPH::RVec3(x * 1.05f, 0.6f + y * 1.1f, z * 1.05f), JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, 1}, JPH::EActivation::Activate);
    const auto start = Clock::now();
    const int steps = 120;
    for (int i = 0; i < steps; ++i) system.Update(1.0f / 60, 1, &memory, &jobs);
    const double ms = since(start);
    std::printf("physics-step %.3f ms (y %.3f)\n", ms / steps, double(bodies.GetPosition(last).GetY()));
  }
  JPH::UnregisterTypes();
  delete JPH::Factory::sInstance;
}
void ok(ktx_error_code_e r) { if (r != KTX_SUCCESS) { std::printf("KTX: %s\n", ktxErrorString(r)); std::exit(1); } }
void textures() {
  const ktx_uint32_t n = 512;
  std::vector<ktx_uint8_t> pixels(n * n * 4);
  for (ktx_uint32_t y = 0; y < n; ++y) for (ktx_uint32_t x = 0; x < n; ++x) {
    auto* p = &pixels[(y * n + x) * 4];
    p[0] = ktx_uint8_t(x ^ y); p[1] = ktx_uint8_t(x * y / 64); p[2] = ktx_uint8_t((x / 16 + y / 16) % 2 * 200); p[3] = 255;
  }
  ktxTextureCreateInfo info{};
  info.vkFormat = 43; info.baseWidth = info.baseHeight = n; info.baseDepth = 1; info.numDimensions = 2; info.numLevels = info.numLayers = info.numFaces = 1;
  ktxTexture2* made = nullptr;
  ok(ktxTexture2_Create(&info, KTX_TEXTURE_CREATE_ALLOC_STORAGE, &made));
  ok(ktxTexture_SetImageFromMemory(ktxTexture(made), 0, 0, 0, pixels.data(), pixels.size()));
  ktxBasisParams params{}; params.structSize = sizeof params; params.threadCount = 1; params.compressionLevel = 1; params.qualityLevel = 128;
  auto start = Clock::now();
  ok(ktxTexture2_CompressBasisEx(made, &params));
  std::printf("ktx-pack %.1f ms\n", since(start));
  ktx_uint8_t* bytes = nullptr; ktx_size_t size = 0;
  ok(ktxTexture_WriteToMemory(ktxTexture(made), &bytes, &size));
  double total = 0;
  for (int i = 0; i < 10; ++i) {
    ktxTexture2* read = nullptr;
    start = Clock::now();
    ok(ktxTexture2_CreateFromMemory(bytes, size, KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT, &read));
    ok(ktxTexture2_TranscodeBasis(read, KTX_TTF_BC7_RGBA, 0));
    total += since(start);
    ktxTexture_Destroy(ktxTexture(read));
  }
  std::printf("ktx-decode %.2f ms\n", total / 10);
  ktxTexture_Destroy(ktxTexture(made));
}
}
int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  physics();
  textures();
  const auto start = Clock::now();
  const auto sum = containers(20);
  std::printf("containers %.1f ms (%llu)\n", since(start), (unsigned long long)sum);
}
