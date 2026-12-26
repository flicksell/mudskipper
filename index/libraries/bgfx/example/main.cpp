#include <bgfx/bgfx.h>

int main() {
    bgfx::RendererType::Enum types[bgfx::RendererType::Count];
    return bgfx::getSupportedRenderers(bgfx::RendererType::Count, types) > 0 ? 0 : 1;
}
