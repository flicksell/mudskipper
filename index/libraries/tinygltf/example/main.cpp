#include <cstring>
#include <tiny_gltf_v3.h>

int main() {
    const char* json = "{\"asset\":{\"version\":\"2.0\"}}";
    tg3_parse_options opts;
    tg3_parse_options_init(&opts);
    tg3_model model{};
    tg3_error_stack errs{};
    tg3_error_code rc = tg3_parse(&model, &errs, reinterpret_cast<const uint8_t*>(json), std::strlen(json), nullptr, 0, &opts);
    tg3_model_free(&model);
    return rc == TG3_OK ? 0 : 1;
}
