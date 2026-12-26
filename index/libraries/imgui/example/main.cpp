#include <imgui.h>

int main() {
    return ImGui::GetVersion() != nullptr ? 0 : 1;
}
