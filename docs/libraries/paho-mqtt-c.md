- **The default target is the asynchronous client with TLS** (`MQTTAsync.h`). For the synchronous one (`MQTTClient.h`):

```toml
[dependencies]
paho-mqtt-c = { targets = ["eclipse-paho-mqtt-c::paho-mqtt3cs-static"] }
```
