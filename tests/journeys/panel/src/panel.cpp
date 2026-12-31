#include <mixer/panel.hpp>

#include <cstdio>

namespace mixer {

void panel(State& state) {
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize({320, 200});
  ImGui::Begin("Mixer", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
  if (ImGui::Button("Reset", {80, 20})) {
    state.volume.fill(0.5F);
    ++state.resets;
  }
  ImGui::SameLine();
  ImGui::Checkbox("Muted", &state.muted);
  for (std::size_t i = 0; i < state.volume.size(); ++i) {
    char label[16];
    std::snprintf(label, sizeof label, "Track %d", int(i) + 1);
    ImGui::SliderFloat(label, &state.volume[i], 0.0F, 1.0F);
  }
  ImGui::End();
}

}  // namespace mixer
