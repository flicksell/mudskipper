#include <imgui.h>
#include <imgui_node_editor.h>

int main() {
    ImGui::CreateContext();
    ax::NodeEditor::Config config;
    config.SettingsFile = nullptr;
    ax::NodeEditor::EditorContext* editor = ax::NodeEditor::CreateEditor(&config);
    bool ok = editor != nullptr;
    ax::NodeEditor::DestroyEditor(editor);
    ImGui::DestroyContext();
    return ok ? 0 : 1;
}
