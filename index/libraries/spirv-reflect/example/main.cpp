#include <spirv_reflect.h>

int main() {
    const unsigned int junk[8] = {};
    SpvReflectShaderModule module = {};
    return spvReflectCreateShaderModule(sizeof junk, junk, &module) == SPV_REFLECT_RESULT_SUCCESS ? 1 : 0;
}
