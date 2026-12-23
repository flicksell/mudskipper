// A Dear ImGui window through GLFW and OpenGL 3.
// `--headless` builds one frame of the same interface without a window and prints its size.
#include <cstdio>
#include <string>

#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <GLFW/glfw3.h>

struct Settings {
  float volume = 0.5F;
  bool muted = false;
};

void draw_settings(Settings& settings) {
  ImGui::SetNextWindowPos({20, 20}, ImGuiCond_FirstUseEver);
  ImGui::Begin("Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
  ImGui::Text("Dear ImGui %s", ImGui::GetVersion());
  ImGui::SliderFloat("Volume", &settings.volume, 0.0F, 1.0F);
  ImGui::Checkbox("Muted", &settings.muted);
  ImGui::End();
}

int run_headless() {
  ImGui::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.DisplaySize = {640, 360};
  io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;  // no renderer asks for the font atlas
  Settings settings;
  // A window that sizes itself to its content is drawn from its second frame on.
  for (int frame = 0; frame < 2; ++frame) {
    ImGui::NewFrame();
    draw_settings(settings);
    ImGui::Render();
  }
  const int vertices = ImGui::GetDrawData()->TotalVtxCount;
  std::printf("Dear ImGui %s, GLFW %d.%d: a frame of %s vertices\n", ImGui::GetVersion(), GLFW_VERSION_MAJOR,
              GLFW_VERSION_MINOR, vertices > 100 ? "more than 100" : "too few");
  ImGui::DestroyContext();
  return vertices > 100 ? 0 : 1;
}

int run_window() {
  if (!glfwInit()) return 1;
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
  GLFWwindow* window = glfwCreateWindow(640, 360, "imgui-app", nullptr, nullptr);
  if (window == nullptr) return 1;
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);

  ImGui::CreateContext();
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init("#version 150");
  Settings settings;
  while (!glfwWindowShouldClose(window)) {
    glfwPollEvents();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    draw_settings(settings);
    ImGui::Render();
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    glfwSwapBuffers(window);
  }
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
  return 0;
}

int main(int argc, char** argv) {
  return argc == 2 && std::string(argv[1]) == "--headless" ? run_headless() : run_window();
}
