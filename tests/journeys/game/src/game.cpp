#include <catcher/game.hpp>

namespace catcher {

void Game::handle(const SDL_Event& event) {
  if (event.type == SDL_EVENT_QUIT) running = false;
  if (event.type == SDL_EVENT_KEY_DOWN) {
    if (event.key.key == SDLK_LEFT) direction_ = -1;
    if (event.key.key == SDLK_RIGHT) direction_ = 1;
    if (event.key.key == SDLK_ESCAPE) running = false;
  }
  if (event.type == SDL_EVENT_KEY_UP) direction_ = 0;
}

void Game::step(float seconds) {
  fish.x = SDL_clamp(fish.x + direction_ * 160 * seconds, 0.0F, kWidth - fish.w);
  drop.y += 90 * seconds;
  if (SDL_HasRectIntersectionFloat(&fish, &drop)) {
    ++caught;
    next_drop();
  } else if (drop.y > kHeight) {
    ++missed;
    next_drop();
  }
}

void Game::next_drop() {
  drop.y = 0;
  drop.x = SDL_fmodf(drop.x + 97, kWidth - drop.w);
}

}  // namespace catcher
