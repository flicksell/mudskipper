#include <memory>
#include <prometheus/counter.h>
#include <prometheus/exposer.h>
#include <prometheus/registry.h>
#include <prometheus/text_serializer.h>

int main() {
    auto registry = std::make_shared<prometheus::Registry>();
    prometheus::BuildCounter().Name("hits").Register(*registry).Add({}).Increment();
    auto text = prometheus::TextSerializer().Serialize(registry->Collect());
    return text.find("hits 1") != std::string::npos ? 0 : 1;
}
