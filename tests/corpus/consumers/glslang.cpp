#include <glslang/Public/ShaderLang.h>

int main() {
    if (!glslang::InitializeProcess()) return 1;
    glslang::FinalizeProcess();
    return 0;
}
