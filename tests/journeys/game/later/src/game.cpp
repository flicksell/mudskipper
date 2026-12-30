#include <catcher/game.hpp>

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>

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
  const glm::vec2 mouth{fish.x + fish.w / 2, fish.y + fish.h / 2};
  const glm::vec2 middle{drop.x + drop.w / 2, drop.y + drop.h / 2};
  if (glm::distance(mouth, middle) < fish.w / 2) {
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
