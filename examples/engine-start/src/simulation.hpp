#pragma once

#include <memory>

#include <entt/entity/registry.hpp>
#include <glm/vec3.hpp>

struct Position {
  glm::vec3 value;
};

// Entities whose positions follow the bodies of a physics world: a floor, and balls that fall on it.
class Simulation {
 public:
  Simulation();
  ~Simulation();

  entt::entity add_ball(glm::vec3 position, float radius);
  void step(float seconds);

  entt::registry entities;

 private:
  struct Physics;
  std::unique_ptr<Physics> physics_;
};
