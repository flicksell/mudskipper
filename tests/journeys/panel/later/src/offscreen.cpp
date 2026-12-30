#include <mixer/panel.hpp>

#include <implot.h>

namespace mixer {

Offscreen::Offscreen() {
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {640, 360};
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
}

Offscreen::~Offscreen() {
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
}

void Offscreen::mouse(float x, float y, bool down) {
  ImGui::GetIO().AddMousePosEvent(x, y);
  ImGui::GetIO().AddMouseButtonEvent(0, down);
}

int Offscreen::frame(State& state) {
  ImGui::GetIO().DeltaTime = 1.0F / 60;
  ImGui::NewFrame();
  panel(state);
  ImGui::Render();
  return ImGui::GetDrawData()->TotalVtxCount;
}

}  // namespace mixer
