#include <catcher/game.hpp>

#include <SDL3_image/SDL_image.h>

namespace catcher {

SDL_Texture* load_picture(SDL_Renderer* renderer, const char* file) {
  return IMG_LoadTexture(renderer, file);
}

void draw(SDL_Renderer* renderer, SDL_Texture* picture, const Game& game) {
  SDL_SetRenderDrawColor(renderer, 16, 32, 64, 255);
  SDL_RenderClear(renderer);
  SDL_RenderTexture(renderer, picture, nullptr, &game.fish);
  SDL_SetRenderDrawColor(renderer, 120, 200, 255, 255);
  SDL_RenderFillRect(renderer, &game.drop);
  SDL_RenderPresent(renderer);
}

}  // namespace catcher
