#include <imgui.h>
#include <ImGuizmo.h>

int main() {
    ImGui::CreateContext();
    ImGuizmo::SetOrthographic(true);
    ImGui::DestroyContext();
    return 0;
}
