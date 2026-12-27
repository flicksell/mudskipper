// A key that goes down and up reaches the game, the overlay is laid out, and a tone is heard.
#include "window.hpp"

#include "check.hpp"
#include "overlay.hpp"
#include "sound.hpp"

int main() {
  Window window("test", 640, 360, true);
  SDL_Event event{};
  event.type = SDL_EVENT_KEY_DOWN;
  event.key.scancode = SDL_SCANCODE_W;
  SDL_PushEvent(&event);
  CHECK(window.poll());
  CHECK(window.pressed(SDL_SCANCODE_W));
  event.type = SDL_EVENT_KEY_UP;
  SDL_PushEvent(&event);
  CHECK(window.poll());
  CHECK(!window.pressed(SDL_SCANCODE_W));
  event.type = SDL_EVENT_QUIT;
  SDL_PushEvent(&event);
  CHECK(!window.poll());

  Overlay overlay(window, nullptr);
  overlay.frame(1);  // a window that sizes itself is drawn from its second frame on
  CHECK(overlay.frame(1) > 0);

  const float loudest = loudest_sample_of_tone(440);
  CHECK(loudest > 0.4F && loudest < 0.6F);
}
