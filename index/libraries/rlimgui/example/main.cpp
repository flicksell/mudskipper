#include <raylib.h>
#include <imgui.h>
#include <rlImGui.h>

int main() {
    rlImGuiBeginInitImGui();
    bool ok = ImGui::GetCurrentContext() != nullptr;
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
