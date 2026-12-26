#include <MQTTAsync.h>

int main() {
    MQTTAsync client = nullptr;
    int ok = MQTTAsync_create(&client, "ssl://localhost:8883", "id", MQTTCLIENT_PERSISTENCE_NONE, nullptr);
    MQTTAsync_destroy(&client);
    return ok == MQTTASYNC_SUCCESS ? 0 : 1;
}
