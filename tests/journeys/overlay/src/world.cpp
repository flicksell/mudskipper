#include <rocks/world.hpp>

#include "profiling.hpp"

namespace rocks {

World::World(int count) {
  for (int i = 0; i < count; ++i) {
    const auto n = static_cast<float>(i);
    rocks_.push_back({n * 7, n * 3, 10 + n, 5 - n});
  }
}

void World::step(float seconds) {
  ZoneScoped;
  for (Rock& rock : rocks_) {
    rock.x += rock.dx * seconds;
    rock.y += rock.dy * seconds;
    if (rock.x < 0 || rock.x > 640) rock.dx = -rock.dx;
    if (rock.y < 0 || rock.y > 360) rock.dy = -rock.dy;
  }
}

}  // namespace rocks
