#include <imgui.h>
#include <implot3d.h>

int main() {
    ImGui::CreateContext();
    bool ok = ImPlot3D::CreateContext() != nullptr;
    ImPlot3D::DestroyContext();
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
