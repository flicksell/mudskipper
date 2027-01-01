#include "overlay.hpp"

#if __has_include(<imgui.h>)
#include <imgui.h>

namespace rocks {

int draw_overlay(const World& world) {
  static ImGuiContext* context = nullptr;
  if (!context) {
    context = ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().DisplaySize = {640, 360};
    ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  }
  ImGui::GetIO().DeltaTime = 1.0F / 60;
  ImGui::NewFrame();
  ImGui::Begin("rocks overlay");
  for (const Rock& rock : world.rocks()) ImGui::Text("%.1f %.1f", rock.x, rock.y);
  ImGui::End();
  ImGui::Render();
  return ImGui::GetDrawData()->TotalVtxCount;
}

}  // namespace rocks
#else
namespace rocks {
int draw_overlay(const World&) { return 0; }
}  // namespace rocks
#endif
