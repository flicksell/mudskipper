#include <mqtt/async_client.h>

int main() {
    mqtt::async_client client("ssl://localhost:8883", "id");
    auto message = mqtt::make_message("topic", "payload");
    return !client.is_connected() && message->get_payload_str() == "payload" ? 0 : 1;
}
