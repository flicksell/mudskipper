#include <SDL3_net/SDL_net.h>

int main() {
    return NET_Version() > 0 ? 0 : 1;
}
