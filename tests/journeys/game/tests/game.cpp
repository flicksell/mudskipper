#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <catcher/game.hpp>

static SDL_Event key(SDL_EventType type, SDL_Keycode code) {
  SDL_Event event{};
  event.type = type;
  event.key.key = code;
  return event;
}

TEST_CASE("the arrow keys move the fish") {
  catcher::Game game;
  const float before = game.fish.x;
  game.handle(key(SDL_EVENT_KEY_DOWN, SDLK_RIGHT));
  game.step(0.1F);
  CHECK(game.fish.x > before);
  game.handle(key(SDL_EVENT_KEY_UP, SDLK_RIGHT));
  const float after = game.fish.x;
  game.step(0.1F);
  CHECK(game.fish.x == after);
}

TEST_CASE("a drop on the fish is caught") {
  catcher::Game game;
  game.drop.x = game.fish.x + 4;
  for (int i = 0; i < 300 && game.caught == 0; ++i) game.step(1.0F / 60);
  CHECK(game.caught == 1);
  CHECK(game.missed == 0);
}

TEST_CASE("a key that SDL was sent reaches the game") {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  REQUIRE(SDL_Init(SDL_INIT_VIDEO));
  SDL_Event sent = key(SDL_EVENT_KEY_DOWN, SDLK_ESCAPE);
  REQUIRE(SDL_PushEvent(&sent));
  catcher::Game game;
  for (SDL_Event event; SDL_PollEvent(&event);) game.handle(event);
  CHECK_FALSE(game.running);
  SDL_Quit();
}

int main(int argc, char** argv) { return doctest::Context(argc, argv).run(); }
