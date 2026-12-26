#include <imgui.h>
#include <implot.h>

int main() {
    ImGui::CreateContext();
    ImPlot::CreateContext();
    const bool made = ImPlot::GetCurrentContext() != nullptr;
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    return made ? 0 : 1;
}
