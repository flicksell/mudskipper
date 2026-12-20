#define CGLTF_IMPLEMENTATION
#include <cgltf.h>
#include <cstring>

int main() {
    const char* json = "{\"asset\":{\"version\":\"2.0\"}}";
    cgltf_options options{};
    cgltf_data* data = nullptr;
    cgltf_result rc = cgltf_parse(&options, json, std::strlen(json), &data);
    if (rc != cgltf_result_success || !data) return 1;
    cgltf_free(data);
    return 0;
}
