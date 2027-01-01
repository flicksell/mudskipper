#pragma once

#include <vector>

namespace rocks {

struct Rock {
  float x, y;    // where it is
  float dx, dy;  // how far it goes in a second
};

class World {
 public:
  explicit World(int count);
  void step(float seconds);
  const std::vector<Rock>& rocks() const { return rocks_; }

 private:
  std::vector<Rock> rocks_;
};

}  // namespace rocks
