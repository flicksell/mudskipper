// A ball falls, and comes to rest on the floor.
#include "simulation.hpp"

#include <glm/geometric.hpp>

#include "check.hpp"

int main() {
  Simulation simulation;
  const entt::entity ball = simulation.add_ball({0, 5, 0}, 0.5F);
  simulation.step(1.0F / 60);
  CHECK(simulation.entities.get<Position>(ball).value.y < 5);
  for (int step = 0; step < 240; ++step) simulation.step(1.0F / 60);
  CHECK(glm::distance(simulation.entities.get<Position>(ball).value, glm::vec3(0, 0.5F, 0)) < 0.05F);
}
