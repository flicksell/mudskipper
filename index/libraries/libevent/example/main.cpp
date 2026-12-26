#include <event2/event.h>

int main() {
    return event_get_version() != nullptr ? 0 : 1;
}
