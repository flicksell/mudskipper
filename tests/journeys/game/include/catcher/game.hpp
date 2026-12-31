#pragma once

#include <SDL3/SDL.h>

namespace catcher {

constexpr float kWidth = 320;
constexpr float kHeight = 240;

// A fish that the arrow keys move, and drops that it catches.
class Game {
 public:
  void handle(const SDL_Event& event);
  void step(float seconds);

  SDL_FRect fish{144, 208, 32, 24};
  SDL_FRect drop{100, 0, 8, 8};
  int caught = 0;
  int missed = 0;
  bool running = true;

 private:
  float direction_ = 0;
  void next_drop();
};

SDL_Texture* load_picture(SDL_Renderer* renderer, const char* file);
void draw(SDL_Renderer* renderer, SDL_Texture* picture, const Game& game);

}  // namespace catcher
