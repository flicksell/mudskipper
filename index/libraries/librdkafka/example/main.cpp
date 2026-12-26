#include <string>
#include <librdkafka/rdkafkacpp.h>

int main() {
    std::string error;
    RdKafka::Conf *conf = RdKafka::Conf::create(RdKafka::Conf::CONF_GLOBAL);
    bool ok = conf->set("security.protocol", "ssl", error) == RdKafka::Conf::CONF_OK;
    delete conf;
    return ok && RdKafka::version() > 0 ? 0 : 1;
}
