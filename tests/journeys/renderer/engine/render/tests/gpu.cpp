#include <render/gpu.hpp>
#include <render/shaders.hpp>

int main() {
  const render::Gpu gpu("test");  // without a driver too
  return render::place(100) >= 100 && render::words_of_ball() > 20 ? 0 : 1;
}
