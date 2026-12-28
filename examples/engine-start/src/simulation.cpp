#include "simulation.hpp"

#include <Jolt/Jolt.h>  // before every other header of Jolt

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>
#include <tracy/Tracy.hpp>

namespace {

// Two layers: what never moves, and what does.
constexpr JPH::ObjectLayer kStill = 0;
constexpr JPH::ObjectLayer kMoving = 1;

struct Layers final : JPH::BroadPhaseLayerInterface {
  JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
  JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
    return JPH::BroadPhaseLayer(static_cast<JPH::BroadPhaseLayer::Type>(layer));
  }
};
struct LayerPairs final : JPH::ObjectLayerPairFilter {
  bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override { return a == kMoving || b == kMoving; }
};
struct LayerFilter final : JPH::ObjectVsBroadPhaseLayerFilter {
  bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override {
    return a == kMoving || b == JPH::BroadPhaseLayer(kMoving);
  }
};

// What Jolt needs once in a program, before anything else of it.
struct Jolt {
  Jolt() {
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory;
    JPH::RegisterTypes();
  }
  ~Jolt() {
    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
  }
};

}  // namespace

struct Simulation::Physics {
  Jolt jolt;
  Layers layers;
  LayerPairs pairs;
  LayerFilter filter;
  JPH::TempAllocatorImpl memory{8 * 1024 * 1024};
  JPH::JobSystemThreadPool jobs{JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, 2};
  JPH::PhysicsSystem system;
};

Simulation::Simulation() : physics_(std::make_unique<Physics>()) {
  physics_->system.Init(1024, 0, 1024, 1024, physics_->layers, physics_->filter, physics_->pairs);
  const JPH::BodyCreationSettings floor(new JPH::BoxShape(JPH::Vec3(50, 1, 50)), JPH::RVec3(0, -1, 0),
                                        JPH::Quat::sIdentity(), JPH::EMotionType::Static, kStill);
  physics_->system.GetBodyInterface().CreateAndAddBody(floor, JPH::EActivation::DontActivate);
}

Simulation::~Simulation() = default;

entt::entity Simulation::add_ball(glm::vec3 position, float radius) {
  const JPH::BodyCreationSettings ball(new JPH::SphereShape(radius), JPH::RVec3(position.x, position.y, position.z),
                                       JPH::Quat::sIdentity(), JPH::EMotionType::Dynamic, kMoving);
  const entt::entity entity = entities.create();
  entities.emplace<Position>(entity, position);
  entities.emplace<JPH::BodyID>(entity,
                                physics_->system.GetBodyInterface().CreateAndAddBody(ball, JPH::EActivation::Activate));
  return entity;
}

void Simulation::step(float seconds) {
  ZoneScoped;
  physics_->system.Update(seconds, 1, &physics_->memory, &physics_->jobs);
  const JPH::BodyInterface& bodies = physics_->system.GetBodyInterface();
  for (auto [entity, position, body] : entities.view<Position, const JPH::BodyID>().each()) {
    const JPH::RVec3 at = bodies.GetPosition(body);
    position.value = {static_cast<float>(at.GetX()), static_cast<float>(at.GetY()), static_cast<float>(at.GetZ())};
  }
}
