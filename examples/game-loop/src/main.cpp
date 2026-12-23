// A ball that bounces in a window, stepped 60 times a second whatever the frame rate.
// `--headless` uses SDL's dummy video driver: no window, 120 steps, then the final state.
#include <cstdio>
#include <string>

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

constexpr float kWidth = 640;
constexpr float kHeight = 360;
constexpr float kStep = 1.0F / 60;

struct Ball {
  SDL_FRect box{40, 40, 24, 24};
  float vx = 260;
  float vy = 180;
  int bounces = 0;

  void step(float seconds) {
    box.x += vx * seconds;
    box.y += vy * seconds;
    bounce(box.x, vx, kWidth - box.w);
    bounce(box.y, vy, kHeight - box.h);
  }

 private:
  void bounce(float& position, float& speed, float limit) {
    if (position >= 0 && position <= limit) return;
    position = SDL_clamp(position, 0.0F, limit);
    speed = -speed;
    ++bounces;
  }
};

void draw(SDL_Renderer* renderer, const Ball& ball) {
  SDL_SetRenderDrawColor(renderer, 24, 28, 36, 255);
  SDL_RenderClear(renderer);
  SDL_SetRenderDrawColor(renderer, 240, 180, 60, 255);
  SDL_RenderFillRect(renderer, &ball.box);
  SDL_RenderPresent(renderer);
}

int fail(const char* what) {
  std::fprintf(stderr, "%s: %s\n", what, SDL_GetError());
  return 1;
}

int main(int argc, char** argv) {
  const bool headless = argc == 2 && std::string(argv[1]) == "--headless";
  if (headless) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  if (!SDL_Init(SDL_INIT_VIDEO)) return fail("SDL_Init");

  SDL_Window* window = nullptr;
  SDL_Renderer* renderer = nullptr;
  if (!SDL_CreateWindowAndRenderer("game-loop", int(kWidth), int(kHeight), 0, &window, &renderer)) {
    return fail("SDL_CreateWindowAndRenderer");
  }

  Ball ball;
  if (headless) {
    for (int frame = 0; frame < 120; ++frame) {
      ball.step(kStep);
      draw(renderer, ball);
    }
    std::printf("driver %s: 120 frames, ball at %.0f,%.0f after %d bounces\n", SDL_GetCurrentVideoDriver(),
                ball.box.x, ball.box.y, ball.bounces);
  } else {
    SDL_SetRenderVSync(renderer, 1);
    float behind = 0;
    Uint64 last = SDL_GetTicksNS();
    for (bool running = true; running;) {
      for (SDL_Event event; SDL_PollEvent(&event);) {
        if (event.type == SDL_EVENT_QUIT) running = false;
      }
      const Uint64 now = SDL_GetTicksNS();
      behind += SDL_min(float(now - last) / 1e9F, 0.25F);
      last = now;
      for (; behind >= kStep; behind -= kStep) ball.step(kStep);
      draw(renderer, ball);
    }
  }
  SDL_DestroyRenderer(renderer);
  SDL_DestroyWindow(window);
  SDL_Quit();
  return ball.bounces > 0 || !headless ? 0 : 1;
}
