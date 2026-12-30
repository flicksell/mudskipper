// Starts every part of an engine without a screen, runs two seconds of the game, and says what each
// part found. A machine without a graphics driver or a sound card passes too.
#include <exception>
#include <string>

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <tracy/Tracy.hpp>

#include "assets.hpp"
#include "direct3d.hpp"
#include "gpu.hpp"
#include "overlay.hpp"
#include "shaders.hpp"
#include "simulation.hpp"
#include "sound.hpp"
#include "window.hpp"

int run() {
  Window window("engine-start", 1280, 720, true);
  spdlog::info("window: SDL {}.{}.{}, driver {}", SDL_MAJOR_VERSION, SDL_MINOR_VERSION, SDL_MICRO_VERSION,
               SDL_GetCurrentVideoDriver());

  const Model floor = load_model("assets/floor.gltf");
  const auto texture = pack_texture(floor.base_color);
  spdlog::info("assets: {} vertices, {} indices, an image of {}x{}: {} bytes as KTX 2, {} on the GPU",
               floor.mesh.vertices.size(), floor.mesh.indices.size(), floor.base_color.width, floor.base_color.height,
               texture.size(), unpack_texture(texture).size());

  const ShaderInfo shader = reflect(mesh_fragment_shader);
  spdlog::info("shaders: mesh.frag binds {} and takes {} bytes of push constants", shader.bindings.at(0),
               shader.push_constants);

  std::string what;
  const auto gpu = Gpu::open(what);
  if (gpu) {
    const bool works = gpu->upload(std::as_bytes(std::span(floor.mesh.vertices))) && gpu->accepts(mesh_vertex_shader) &&
                       gpu->accepts(mesh_fragment_shader);
    spdlog::info("Vulkan: {}, buffer and shaders {}, {}", gpu->name(), works ? "work" : "FAIL",
                 gpu->validated ? fmt::format("{} mistakes found by the validation layer", gpu->mistakes.load())
                                : "not validated");
    if (!works || gpu->mistakes != 0) return 1;
  } else {
    spdlog::warn("Vulkan: {}", what);
  }
  const bool direct3d = try_direct3d(what);
  spdlog::info("Direct3D: {}{}", what, direct3d ? "" : ", which FAILS");
  if (!direct3d) return 1;

  Simulation simulation;
  const entt::entity ball = simulation.add_ball({0, 5, 0}, 0.5F);
  Overlay overlay(window, gpu.get());
  int vertices = 0;
  for (int frame = 0; frame < 120 && window.poll(); ++frame) {
    simulation.step(1.0F / 60);
    vertices = overlay.frame(1);
    FrameMark;
  }
  const float height = simulation.entities.get<Position>(ball).value.y;
  spdlog::info("simulation: after two seconds the ball lies at a height of {:.2f}", height);
  spdlog::info("overlay: {}", vertices > 0 ? "laid out" : "EMPTY");
  spdlog::info("sound: the loudest sample of the tone is {:.2f}", loudest_sample_of_tone(440));
  spdlog::info("every part started");
  return vertices > 0 ? 0 : 1;
}

int main() {
  try {
    return run();
  } catch (const std::exception& error) {
    spdlog::error("{}", error.what());
    return 1;
  }
}
