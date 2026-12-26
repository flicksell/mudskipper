#include <imgui.h>
#include <imnodes.h>

int main() {
    ImGui::CreateContext();
    bool ok = ImNodes::CreateContext() != nullptr;
    ImNodes::DestroyContext();
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
