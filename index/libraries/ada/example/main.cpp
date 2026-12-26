#include <ada.h>

int main() {
    auto url = ada::parse<ada::url_aggregator>("https://example.com/a");
    return url && url->get_hostname() == "example.com" ? 0 : 1;
}
