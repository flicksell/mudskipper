#include <SFML/System/Clock.hpp>
#include <SFML/System/Time.hpp>
#include <SFML/Window/VideoMode.hpp>

int main() {
    const sf::Clock clock;
    const sf::VideoMode mode({640, 480});
    return clock.getElapsedTime() >= sf::Time::Zero && mode.size.x == 640 ? 0 : 1;
}
